#include "gui/sound_panel.h"

#include <QApplication>
#include <QButtonGroup>
#include <QComboBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QStackedWidget>
#include <QStyle>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

#include "gui/controller.h"
#include "gui/icons.h"
#include "gui/knob.h"
#include "gui/sound_views.h"
#include "playback/effects.h"
#include "project/sound_presets.h"

namespace fl::ui {

namespace {

// A plug-in module (a faceplate in its own shade) holding one group; returns its body layout.
QVBoxLayout* addModule(QVBoxLayout* parent, PluginModule::Kind kind, const QString& title, const QString& sub,
                       QHBoxLayout** header = nullptr) {
    auto* module = new PluginModule(kind);
    auto* v = new QVBoxLayout(module);
    v->setContentsMargins(12, 8, 12, 9);
    v->setSpacing(6);
    QHBoxLayout* h = PluginModule::addHeader(v, title, sub);
    if (header) *header = h;
    parent->addWidget(module);
    return v;
}

QFormLayout* form() {
    auto* f = new QFormLayout;
    f->setContentsMargins(0, 2, 0, 2);
    f->setHorizontalSpacing(10);
    f->setVerticalSpacing(7);
    f->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    f->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    return f;
}

QHBoxLayout* knobRow() {
    auto* h = new QHBoxLayout;
    h->setContentsMargins(0, 2, 0, 0);
    h->setSpacing(0);
    return h;
}

QComboBox* combo(const QString& tip) {
    auto* b = new QComboBox;
    b->setMinimumContentsLength(8);
    b->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    b->setToolTip(tip);
    return b;
}

QString pct(double v) { return QString("%1 %").arg(std::lround(v * 100)); }
QString signedPct(double v) {
    const long p = std::lround(v * 100);
    return p == 0 ? QStringLiteral("0") : QString("%1%2").arg(p > 0 ? "+" : "").arg(p);
}
QString times(double v) { return QString("x%1").arg(v, 0, 'f', 2); }

QToolButton* toggle(const QString& text, const QString& tip) {
    auto* b = new QToolButton;
    b->setText(text);
    b->setCheckable(true);
    b->setToolTip(tip);
    b->setFixedSize(28, 22);  // a real button (theme.cpp: raised, lit when on)
    return b;
}

int presetIndex(const SoundSettings& s, bool reverb) {
    if (reverb) {
        for (size_t i = 0; i < reverbPresets().size(); ++i)
            if (reverbPresets()[i].settings == s.reverb) return static_cast<int>(i) + 1;
    } else {
        for (size_t i = 0; i < tonePresets().size(); ++i)
            if (tonePresets()[i].settings == s.tone) return static_cast<int>(i) + 1;
    }
    return 0;
}

// Only what changes the sound of one plucked note (not strum or timing, which need chords
// and a grid).
bool sameNote(const SoundSettings& a, const SoundSettings& b) {
    const ToneSettings &x = a.tone, &y = b.tone;
    return a.profile == b.profile && x.tone == y.tone && x.attack == y.attack && x.body == y.body &&
           x.sustain == y.sustain && x.release == y.release && x.dynamics == y.dynamics && x.variation == y.variation &&
           x.detune == y.detune && x.envAttackMs == y.envAttackMs && x.envHoldMs == y.envHoldMs &&
           x.envDecayMs == y.envDecayMs && x.envSustain == y.envSustain && x.envAttackCurve == y.envAttackCurve &&
           x.envDecayCurve == y.envDecayCurve;
}

}  // namespace

SoundPanel::SoundPanel(Controller* c, QWidget* parent) : QWidget(parent), c_(c) {
    // One narrow column, kept low enough to fit the window without scrolling: presets in the
    // module headers, Reset on the FEEL line, smaller knobs and pictures, tight margins.
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(8);
    QVBoxLayout* v2 = v;  // Effects and Reverb follow in the same column

    // ---- Sound presets: the whole sound (guitar, tone, envelope, effects, reverb), the user's own
    {
        auto* row = new QHBoxLayout;
        row->setContentsMargins(2, 0, 0, 0);
        row->setSpacing(6);
        auto* label = new QLabel(tr("SOUND"));
        label->setObjectName("subsection");
        label->setToolTip(tr("Your saved sounds: the guitar, its tone and envelope, the effects and the reverb"));
        soundPreset_ = new QComboBox;
        soundPreset_->setObjectName("lcdCombo");
        soundPreset_->setMinimumContentsLength(9);
        soundPreset_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        soundPreset_->setToolTip(tr("Your saved sounds (the save button beside it saves the current sound)"));
        connect(soundPreset_, &QComboBox::activated, this, [this](int i) {
            const QString name = soundPreset_->itemData(i).toString();
            if (name.isEmpty()) return;
            if (const auto p = loadUserPreset(PresetKind::Sound, name, c_->sound())) {
                SoundSettings s = p->settings;
                const int profile = c_->voiceNames().indexOf(p->voice);
                if (profile >= 0) s.profile = profile;
                updating_ = true;
                c_->setSound(s);
                updating_ = false;
                refresh(true);
            }
        });
        row->addWidget(label);
        row->addWidget(soundPreset_, 1);
        addPresetButtons(row, PresetKind::Sound);
        v->addLayout(row);
    }

    // ---- Mix: a channel strip per track (fader with a live meter, dB, mute, solo)
    QVBoxLayout* card = addModule(v, PluginModule::Kind::Mix, tr("Mix"), tr("tracks · faders · meters"));
    auto* grid = new QGridLayout;
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(4);
    grid->setVerticalSpacing(4);
    grid->setColumnStretch(1, 1);
    addTrack(grid, 0, tr("Recording"), track::kOriginal, 0, QStringLiteral("Alt+1"), tr("the recording"));
    addTrack(grid, 1, tr("Tab"), track::kTab, 1, QStringLiteral("Alt+2"), tr("the tab played by the guitar"));
    addTrack(grid, 2, tr("Metronome"), track::kMetronome, 2, QStringLiteral("Alt+3"), tr("the metronome"));
    card->addLayout(grid);
    lanesBox_ = new QWidget;
    auto* lanesV = new QVBoxLayout(lanesBox_);
    lanesV->setContentsMargins(0, 4, 0, 0);
    lanesV->setSpacing(4);
    auto* lanesTitle = new QLabel(tr("Recording lanes"));
    lanesTitle->setObjectName("mixHint");
    lanesTitle->setToolTip(tr("The lanes of the timeline, mixed into the Recording track above.\n"
                              "REF: reference only, heard but left out when the recording is analysed."));
    lanesV->addWidget(lanesTitle);
    lanesGrid_ = new QGridLayout;
    lanesGrid_->setContentsMargins(0, 0, 0, 0);
    lanesGrid_->setHorizontalSpacing(4);
    lanesGrid_->setVerticalSpacing(4);
    lanesGrid_->setColumnStretch(1, 1);
    lanesV->addLayout(lanesGrid_);
    lanesBox_->setVisible(false);
    card->addWidget(lanesBox_);
    laneGainTimer_ = new QTimer(this);
    laneGainTimer_->setSingleShot(true);
    laneGainTimer_->setInterval(120);
    connect(laneGainTimer_, &QTimer::timeout, this, [this] {
        if (pendingLane_ >= 0) c_->setLaneGain(pendingLane_, pendingGain_);
        pendingLane_ = -1;
    });
    connect(c_, &Controller::projectChanged, this, &SoundPanel::syncLanes);
    connect(c_, &Controller::audioChanged, this, &SoundPanel::syncLanes);
    connect(c_, &Controller::clipSelectionChanged, this, &SoundPanel::syncLanes);
    card->parentWidget()->setToolTip(tr("Click a name or Alt+1/2/3 to hear only that track · Alt+Shift+1/2/3 mute · "
                                        "Alt+0 all on"));
    meterTimer_ = new QTimer(this);
    meterTimer_->setInterval(33);
    connect(meterTimer_, &QTimer::timeout, this, &SoundPanel::updateMeters);
    connect(c_, &Controller::playStateChanged, this, [this] {
        if (c_->isPlaying()) meterTimer_->start();
    });

    // ---- Guitar sound
    QHBoxLayout* guitarHead = nullptr;
    card = addModule(v, PluginModule::Kind::Guitar, tr("Guitar sound"), tr("voice · tone · feel"), &guitarHead);
    auto* f = form();
    profile_ = combo(tr("The guitar that plays the tab. The sampled guitars are recordings of real "
                        "guitars (GeneralUser GS); the synth ones are the built-in physical model."));
    profile_->addItems(c_->voiceNames());
    connect(profile_, &QComboBox::activated, this, [this] { apply(); });
    f->addRow(tr("Instrument"), profile_);
    tonePreset_ = combo(tr("Tone presets: starting points for the knobs below"));
    tonePreset_->setObjectName("lcdCombo");
    tonePreset_->setMinimumContentsLength(9);
    tonePreset_->addItem(tr("Custom"));
    for (const auto& p : tonePresets()) tonePreset_->addItem(QString::fromStdString(p.name));
    connect(tonePreset_, &QComboBox::activated, this, [this](int i) {
        if (i <= 0) return;
        SoundSettings s = c_->sound();
        s.tone = tonePresets()[static_cast<size_t>(i - 1)].settings;
        updating_ = true;
        c_->setSound(s);
        updating_ = false;
        refresh(true);
    });
    guitarHead->addWidget(tonePreset_);  // in the header, like the presets of Effects and Reverb
    card->addLayout(f);

    // The envelope (Serum-style): drag its points, curves and values; the note under it is
    // rendered again shortly after.
    envelope_ = new AmpEnvelopeView;
    card->addWidget(envelope_);
    connect(envelope_, &AmpEnvelopeView::edited, this, [this](const ToneSettings& t) {
        SoundSettings s = c_->sound();
        s.tone.envAttackMs = t.envAttackMs;
        s.tone.envHoldMs = t.envHoldMs;
        s.tone.envDecayMs = t.envDecayMs;
        s.tone.envSustain = t.envSustain;
        s.tone.envAttackCurve = t.envAttackCurve;
        s.tone.envDecayCurve = t.envDecayCurve;
        s.tone.release = t.release;
        updating_ = true;
        c_->setSound(s);
        updating_ = false;
        updatePresetBoxes(c_->sound());
        if (!sameNote(c_->sound(), rendered_)) envelopeDebounce_->start();
    });
    connect(envelope_, &AmpEnvelopeView::auditionRequested, this, [this] {
        if (envelope_->hasNote()) c_->auditionPreview(envelope_->note(), envelope_->rate());
    });

    QHBoxLayout* row = knobRow();
    Knob* tone = addKnob(row, tr("Tone"), -1, 1, [](SoundSettings& s) -> double& { return s.tone.tone; }, signedPct,
                         tr("Round and warm (darker strings, softer top end) ... bright and crisp"));
    tone->setBipolar(true);
    // Pick and Ring are the guitar's own attack and sustain (the envelope above shapes the
    // level on top of them; its R is the string's release).
    attack_ = addKnob(row, tr("Pick"), 0, 1, [](SoundSettings& s) -> double& { return s.tone.attack; }, pct,
                      tr("How the string is plucked: the flesh of a finger (round onset) ... a pick or nail "
                         "(clicky, bright)"));
    addKnob(row, tr("Body"), 0, 1, [](SoundSettings& s) -> double& { return s.tone.body; }, pct,
            tr("Resonance of the guitar body: thin ... full"));
    sustain_ = addKnob(row, tr("Ring"), 0.5, 1.6, [](SoundSettings& s) -> double& { return s.tone.sustain; }, times,
                       tr("How long the strings ring while the note is held: short ... long"));
    card->addLayout(row);

    auto* feel = new QLabel(tr("FEEL"));
    feel->setObjectName("subsection");
    feel->setToolTip(tr("How human the playing is"));
    auto* feelRow = new QHBoxLayout;
    feelRow->setContentsMargins(0, 0, 0, 0);
    feelRow->addWidget(feel);
    feelRow->addStretch(1);
    card->addLayout(feelRow);
    row = knobRow();
    addKnob(row, tr("Variation"), 0, 1, [](SoundSettings& s) -> double& { return s.tone.variation; }, pct,
            tr("Every pluck is slightly different (pick position, tuning, brightness, level), like a real "
               "player and a sample set played round-robin. 0 = every note identical."));
    addKnob(row, tr("Dynamics"), 0, 1, [](SoundSettings& s) -> double& { return s.tone.dynamics; }, pct,
            tr("How much each note's velocity changes loudness and brightness. 0 = all notes about equally loud."));
    addKnob(row, tr("Detune"), 0, 1, [](SoundSettings& s) -> double& { return s.tone.detune; }, pct,
            tr("A real guitar is never perfectly in tune: every string is a few cents off, fretted "
               "notes are a little sharp, and a pluck starts sharp and settles. 0 = exact pitch."));
    addKnob(row, tr("Strum"), 0, 1, [](SoundSettings& s) -> double& { return s.tone.strum; }, pct,
            tr("The strings of a chord sound a few milliseconds apart, low to high on a downstroke "
               "and high to low on an upstroke. 0 = all strings at once."));
    addKnob(row, tr("Timing"), 0, 1, [](SoundSettings& s) -> double& { return s.tone.timing; }, pct,
            tr("Onsets wander a few milliseconds around the grid, like a player and unlike a "
               "sequencer. 0 = exactly on the grid."));
    card->addLayout(row);

    auto* reset = new QToolButton;
    reset->setText(tr("Reset Sound"));
    reset->setAutoRaise(true);
    reset->setToolTip(tr("Back to the default tone and reverb (keeps the instrument)"));
    connect(reset, &QToolButton::clicked, this, [this] {
        SoundSettings s;
        s.profile = c_->sound().profile;
        updating_ = true;
        c_->setSound(s);
        updating_ = false;
        refresh(true);
    });
    feelRow->addWidget(reset);  // on the FEEL line, not a row of its own

    // ---- Effects: clean pedals between the guitar and the reverb
    {
        auto* fxModule = new PluginModule(PluginModule::Kind::Effects);
        auto* fv = new QVBoxLayout(fxModule);
        fv->setContentsMargins(12, 8, 12, 9);
        fv->setSpacing(6);
        QHBoxLayout* fhead = PluginModule::addHeader(fv, tr("Effects"), tr("pedals · before the reverb"));
        auto* fprev = new QToolButton;
        fprev->setObjectName("stepper");
        fprev->setText(QStringLiteral("‹"));
        fprev->setToolTip(tr("Previous effect preset"));
        auto* fnext = new QToolButton;
        fnext->setObjectName("stepper");
        fnext->setText(QStringLiteral("›"));
        fnext->setToolTip(tr("Next effect preset"));
        effectPreset_ = new QComboBox;
        effectPreset_->setObjectName("lcdCombo");
        effectPreset_->setMinimumContentsLength(6);  // room for the save and delete buttons
        effectPreset_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        effectPreset_->setToolTip(tr("Effect presets, then your saved effect chains (the save button saves one)"));
        // Items carry their preset: "b:<index>" built in, "u:<name>" the user's (0 = Custom).
        auto pickFx = [this](int i) {
            const QString key = effectPreset_->itemData(i).toString();
            SoundSettings s = c_->sound();
            if (key.startsWith("b:")) {
                s.effects = effectPresets()[static_cast<size_t>(key.mid(2).toInt())].settings;
            } else if (key.startsWith("u:")) {
                const auto p = loadUserPreset(PresetKind::Effects, key.mid(2), s);
                if (!p) return;
                s.effects = p->settings.effects;
            } else {
                return;
            }
            updating_ = true;
            c_->setSound(s);
            updating_ = false;
            refresh(true);
        };
        connect(effectPreset_, &QComboBox::activated, this, pickFx);
        auto fstep = [this, pickFx](int d) {
            std::vector<int> items;  // the presets in the box, separators and Custom left out
            for (int i = 1; i < effectPreset_->count(); ++i)
                if (!effectPreset_->itemData(i).toString().isEmpty()) items.push_back(i);
            if (items.empty()) return;
            const auto at = std::find(items.begin(), items.end(), effectPreset_->currentIndex());
            const int n = static_cast<int>(items.size());
            const int k = at == items.end() ? (d > 0 ? 0 : n - 1) : (static_cast<int>(at - items.begin()) + d + n) % n;
            pickFx(items[static_cast<size_t>(k)]);
        };
        connect(fprev, &QToolButton::clicked, this, [fstep] { fstep(-1); });
        connect(fnext, &QToolButton::clicked, this, [fstep] { fstep(1); });
        fhead->addWidget(fprev);
        fhead->addWidget(effectPreset_);
        fhead->addWidget(fnext);
        addPresetButtons(fhead, PresetKind::Effects);

        // The pedal chips: one shows its controls below; a lit chip is an effect that is on.
        auto* chips = new QHBoxLayout;
        chips->setSpacing(4);
        auto* pages = new QStackedWidget;
        auto* chipGroup = new QButtonGroup(this);
        chipGroup->setExclusive(true);
        auto hz = [](double x) { return QString("%1 Hz").arg(x, 0, 'f', x < 1 ? 2 : 1); };
        auto addUnit = [&](const QString& name, const QString& what, std::function<bool&(SoundSettings&)> on) {
            auto* chip = new QToolButton;
            chip->setObjectName("fxChip");  // theme.cpp: raised when shown, accent text when on
            chip->setText(name);
            chip->setCheckable(true);
            chip->setToolButtonStyle(Qt::ToolButtonTextOnly);
            chip->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            chip->setToolTip(what);
            chipGroup->addButton(chip);
            chips->addWidget(chip);
            auto* page = new QWidget;
            auto* pv = new QVBoxLayout(page);
            pv->setContentsMargins(0, 0, 0, 0);
            pv->setSpacing(4);
            auto* top = new QHBoxLayout;
            top->setSpacing(8);
            auto* power = new PowerButton;
            power->setToolTip(tr("%1 on or off").arg(name));
            top->addWidget(power);
            auto* label = new QLabel(what);
            label->setObjectName("muted");
            label->setWordWrap(true);
            label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            top->addWidget(label, 1);
            pv->addLayout(top);
            const int index = pages->addWidget(page);
            connect(chip, &QToolButton::toggled, pages, [pages, index](bool shown) {
                if (shown) pages->setCurrentIndex(index);
            });
            connect(power, &PowerButton::toggled, this, [this, on](bool checked) {
                if (updating_) return;
                SoundSettings s = c_->sound();
                on(s) = checked;
                updating_ = true;
                c_->setSound(s);
                updating_ = false;
                refresh(true);
            });
            fx_.push_back({chip, power, std::move(on)});
            auto* krow = knobRow();
            pv->addLayout(krow);
            return std::pair{krow, top};
        };
        auto [vibRow, vibTop] = addUnit(tr("Vibrato"), tr("The pitch wavers, like a vibrato pedal or a singer's voice"),
                                        [](SoundSettings& s) -> bool& { return s.effects.vibrato; });
        addKnob(vibRow, tr("Rate"), 1, 10, [](SoundSettings& s) -> double& { return s.effects.vibratoRate; }, hz,
                tr("How fast the pitch moves"));
        addKnob(vibRow, tr("Depth"), 0, 1, [](SoundSettings& s) -> double& { return s.effects.vibratoDepth; },
                [](double x) { return QString("±%1 ct").arg(std::lround(x * 50)); }, tr("How far the pitch moves, in cents"));
        auto [tremRow, tremTop] = addUnit(tr("Tremolo"), tr("The level pulses, as on a vintage amp"),
                                          [](SoundSettings& s) -> bool& { return s.effects.tremolo; });
        addKnob(tremRow, tr("Rate"), 1, 12, [](SoundSettings& s) -> double& { return s.effects.tremoloRate; }, hz,
                tr("How fast the level pulses"));
        addKnob(tremRow, tr("Depth"), 0, 1, [](SoundSettings& s) -> double& { return s.effects.tremoloDepth; }, pct,
                tr("How deep the pulses go"));
        auto [phRow, phTop] = addUnit(tr("Phaser"), tr("Sweeping notches: a slow, hollow whoosh"),
                                      [](SoundSettings& s) -> bool& { return s.effects.phaser; });
        addKnob(phRow, tr("Rate"), 0.05, 3, [](SoundSettings& s) -> double& { return s.effects.phaserRate; }, hz,
                tr("How fast it sweeps"));
        addKnob(phRow, tr("Depth"), 0, 1, [](SoundSettings& s) -> double& { return s.effects.phaserDepth; }, pct,
                tr("How far it sweeps"));
        addKnob(phRow, tr("Resonance"), 0, 0.9, [](SoundSettings& s) -> double& { return s.effects.phaserFeedback; }, pct,
                tr("How strongly the notches sing"));
        auto [chRow, chTop] = addUnit(tr("Chorus"), tr("A swept copy on each side: wide and shimmering"),
                                      [](SoundSettings& s) -> bool& { return s.effects.chorus; });
        addKnob(chRow, tr("Rate"), 0.1, 5, [](SoundSettings& s) -> double& { return s.effects.chorusRate; }, hz,
                tr("How fast the shimmer moves"));
        addKnob(chRow, tr("Depth"), 0, 1, [](SoundSettings& s) -> double& { return s.effects.chorusDepth; }, pct,
                tr("How much it moves"));
        addKnob(chRow, tr("Mix"), 0, 1, [](SoundSettings& s) -> double& { return s.effects.chorusMix; }, pct,
                tr("Dry ... half chorus"));
        auto [dlRow, dlTop] = addUnit(tr("Delay"), tr("Echoes"),
                                      [](SoundSettings& s) -> bool& { return s.effects.delay; });
        delayMode_ = new QComboBox;
        for (const std::string& n : delayModeNames()) delayMode_->addItem(QString::fromStdString(n));
        delayMode_->setToolTip(tr("Mono: every echo in the middle\n"
                                  "Ping-pong: the echoes jump left, right, left ...\n"
                                  "Stereo offset: the right side echoes a little later than the left (Offset): wide\n"
                                  "Tape: a mono echo that wobbles a little and gets darker and softer on every repeat"));
        dlTop->addWidget(delayMode_);
        connect(delayMode_, &QComboBox::activated, this, [this](int i) {
            SoundSettings s = c_->sound();
            s.effects.delayMode = i;
            updating_ = true;
            c_->setSound(s);
            updating_ = false;
            refresh(true);
        });
        delaySync_ = new QComboBox;
        for (const std::string& n : delaySyncNames()) delaySync_->addItem(QString::fromStdString(n));
        delaySync_->setToolTip(tr("Echo time: free (the Time knob) or a note value of the song's tempo"));
        for (QComboBox* b : {delayMode_, delaySync_}) {  // narrow: the panel stays one slim column
            b->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
            b->setMinimumContentsLength(6);
        }
        dlTop->addWidget(delaySync_);
        connect(delaySync_, &QComboBox::activated, this, [this](int i) {
            SoundSettings s = c_->sound();
            s.effects.delaySync = i;
            updating_ = true;
            c_->setSound(s);
            updating_ = false;
            refresh(true);
        });
        delayTime_ = addKnob(dlRow, tr("Time"), 40, 1200, [](SoundSettings& s) -> double& { return s.effects.delayMs; },
                             [](double x) { return QString("%1 ms").arg(std::lround(x)); },
                             tr("Time between the echoes (when not synced to the tempo)"));
        addKnob(dlRow, tr("Repeats"), 0, 0.9, [](SoundSettings& s) -> double& { return s.effects.delayFeedback; }, pct,
                tr("How long the echoes go on"));
        addKnob(dlRow, tr("Mix"), 0, 1, [](SoundSettings& s) -> double& { return s.effects.delayMix; }, pct,
                tr("How loud the echoes are"));
        delayOffset_ = addKnob(dlRow, tr("Offset"), 0, 0.5, [](SoundSettings& s) -> double& { return s.effects.delayOffset; },
                               [](double x) { return QString("+%1 %").arg(std::lround(x * 100)); },
                               tr("Stereo offset: how much later the right side echoes, as a share of the time"));
        addKnob(dlRow, tr("Tone"), 0, 1, [](SoundSettings& s) -> double& { return s.effects.delayTone; }, pct,
                tr("How bright the echoes are: dark (each repeat duller) ... bright"));
        (void)vibTop; (void)tremTop; (void)phTop; (void)chTop;
        fv->addLayout(chips);
        fv->addWidget(pages);
        // Open on the first pedal that is on (else Chorus, the most used).
        SoundSettings now = c_->sound();
        size_t shown = 3;
        for (size_t i = 0; i < fx_.size(); ++i)
            if (fx_[i].on(now)) {
                shown = i;
                break;
            }
        fx_[shown].chip->setChecked(true);
        v2->addWidget(fxModule);
    }

    // ---- Reverb: a small plug-in
    auto* module = new ReverbModule;
    auto* mv = new QVBoxLayout(module);
    mv->setContentsMargins(12, 8, 12, 9);
    mv->setSpacing(6);
    auto* head = new QHBoxLayout;
    head->setSpacing(6);
    power_ = new PowerButton;
    power_->setObjectName("reverbPower");
    power_->setToolTip(tr("Reverb on or off"));
    connect(power_, &PowerButton::toggled, this, [this](bool on) {
        if (updating_) return;
        SoundSettings s = c_->sound();
        if (!on && s.reverb.mix > 0.001) lastMix_ = s.reverb.mix;
        s.reverb.mix = on ? (lastMix_ > 0.001 ? lastMix_ : 0.18) : 0.0;
        updating_ = true;
        c_->setSound(s);
        updating_ = false;
        refresh(true);
    });
    head->addWidget(power_);
    auto* titles = new QVBoxLayout;
    titles->setSpacing(0);
    auto* title = new QLabel(tr("REVERB"));
    title->setObjectName("pluginTitle");
    auto* sub = new QLabel(tr("room · freeverb"));
    sub->setObjectName("pluginSub");
    titles->addWidget(title);
    titles->addWidget(sub);
    head->addLayout(titles);
    head->addStretch(1);
    auto* prev = new QToolButton;
    prev->setObjectName("stepper");
    prev->setText(QStringLiteral("‹"));
    prev->setToolTip(tr("Previous room"));
    auto* next = new QToolButton;
    next->setObjectName("stepper");
    next->setText(QStringLiteral("›"));
    next->setToolTip(tr("Next room"));
    reverbPreset_ = new QComboBox;
    reverbPreset_->setObjectName("lcdCombo");
    reverbPreset_->setMinimumContentsLength(7);
    reverbPreset_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    reverbPreset_->setToolTip(tr("Room presets"));
    reverbPreset_->addItem(tr("Custom"));
    for (const auto& p : reverbPresets()) reverbPreset_->addItem(QString::fromStdString(p.name));
    auto pickRoom = [this](int i) {
        if (i <= 0) return;
        SoundSettings s = c_->sound();
        s.reverb = reverbPresets()[static_cast<size_t>(i - 1)].settings;
        updating_ = true;
        c_->setSound(s);
        updating_ = false;
        refresh(true);
    };
    connect(reverbPreset_, &QComboBox::activated, this, pickRoom);
    auto step = [this, pickRoom](int d) {
        const int n = static_cast<int>(reverbPresets().size());
        int i = reverbPreset_->currentIndex();
        i = i <= 0 ? (d > 0 ? 1 : n) : ((i - 1 + d + n) % n) + 1;
        pickRoom(i);
    };
    connect(prev, &QToolButton::clicked, this, [step] { step(-1); });
    connect(next, &QToolButton::clicked, this, [step] { step(1); });
    head->addWidget(prev);
    head->addWidget(reverbPreset_);
    head->addWidget(next);
    mv->addLayout(head);

    reverbView_ = new ReverbView;
    mv->addWidget(reverbView_);
    row = knobRow();
    addKnob(row, tr("Amount"), 0, 1, [](SoundSettings& s) -> double& { return s.reverb.mix; }, pct,
            tr("How much reverb is mixed in: dry ... wet (0 = off)"));
    addKnob(row, tr("Size"), 0, 1, [](SoundSettings& s) -> double& { return s.reverb.size; }, pct,
            tr("Room size: how long the reverb lasts"));
    addKnob(row, tr("Damping"), 0, 1, [](SoundSettings& s) -> double& { return s.reverb.damping; }, pct,
            tr("How quickly the high frequencies of the reverb die away: bright ... dark"));
    addKnob(row, tr("Pre-delay"), 0, 100, [](SoundSettings& s) -> double& { return s.reverb.preDelayMs; },
            [](double x) { return QString("%1 ms").arg(std::lround(x)); },
            tr("Gap between the note and the start of the reverb (keeps the attack clear)"));
    addKnob(row, tr("Width"), 0, 1, [](SoundSettings& s) -> double& { return s.reverb.width; }, pct,
            tr("Stereo width of the reverb: mono ... wide"));
    mv->addLayout(row);
    reverbParts_ = {reverbView_};
    for (size_t i = controls_.size() - 4; i < controls_.size(); ++i) reverbParts_.push_back(controls_[i].knob);  // all but Amount
    v2->addWidget(module);
    v->addStretch(1);

    envelopeDebounce_ = new QTimer(this);
    envelopeDebounce_->setSingleShot(true);
    envelopeDebounce_->setInterval(40);
    connect(envelopeDebounce_, &QTimer::timeout, this, &SoundPanel::requestEnvelope);

    connect(c_, &Controller::playbackSettingsChanged, this, [this] {
        if (!updating_) refresh(true);
    });
    rebuildUserPresets();
    refresh(false);
    syncLanes();
}

void SoundPanel::syncLanes() {
    const int lanes = c_->laneCount();
    // Rebuild only when lanes come or go or are renamed; otherwise update the values.
    std::string sig = std::to_string(lanes);
    for (int l = 0; l < lanes; ++l) sig += '|' + c_->laneName(l).toStdString();
    if (sig != lanesSig_) {
        lanesSig_ = sig;
        for (LaneStrip& s : laneStrips_)
            for (QWidget* w : std::initializer_list<QWidget*>{s.name, s.fader, s.db, s.mute, s.ref}) w->deleteLater();
        laneStrips_.clear();
        for (int l = 0; l < lanes && lanes > 1; ++l) {
            const QString lname = c_->laneName(l);
            auto* name = new QPushButton(lname);
            name->setObjectName("channelName");
            name->setCheckable(true);
            name->setFocusPolicy(Qt::NoFocus);
            name->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
            name->setMinimumWidth(fontMetrics().horizontalAdvance(tr("Metronome")) + 18);
            name->setMaximumWidth(name->minimumWidth());
            name->setToolTip(tr("Select %1 in the timeline (Analyze then listens to it)").arg(lname));
            auto* fader = new ChannelFader;
            fader->setLane(l);
            fader->setToolTip(tr("Volume of %1 in the recording mix.\nDrag (Shift: fine), double-click: 0 dB.").arg(lname));
            auto* db = new QLabel;
            db->setObjectName("dbReadout");
            db->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            db->setFixedWidth(fontMetrics().horizontalAdvance(QStringLiteral("-00.0 dB")) + 6);
            auto* mute = toggle("M", tr("Mute %1").arg(lname));
            mute->setObjectName("muteButton");
            auto* ref = toggle("R", tr("Reference only: hear %1, but leave it out when the recording is analysed").arg(lname));
            ref->setObjectName("soloButton");
            lanesGrid_->addWidget(name, l, 0);
            lanesGrid_->addWidget(fader, l, 1);
            lanesGrid_->addWidget(db, l, 2);
            lanesGrid_->addWidget(mute, l, 3);
            lanesGrid_->addWidget(ref, l, 4);
            connect(name, &QPushButton::clicked, this, [this, l] {
                c_->selectLane(c_->selectedLane() == l && c_->selectedClip().empty() ? -1 : l);
            });
            connect(fader, &ChannelFader::gainChanged, this, [this, l, db](double v) {
                db->setText(v <= 1e-4 ? QStringLiteral("-∞ dB") : QString("%1 dB").arg(20.0 * std::log10(v), 0, 'f', 1));
                if (updating_) return;
                if (pendingLane_ >= 0 && pendingLane_ != l) c_->setLaneGain(pendingLane_, pendingGain_);
                pendingLane_ = l;
                pendingGain_ = v;
                if (!laneGainTimer_->isActive()) laneGainTimer_->start();
            });
            connect(mute, &QToolButton::toggled, this, [this, l](bool on) {
                if (!updating_) c_->setLaneMuted(l, on);
            });
            connect(ref, &QToolButton::toggled, this, [this, l](bool on) {
                if (!updating_) c_->setLaneReference(l, on);
            });
            laneStrips_.push_back({l, name, fader, db, mute, ref});
        }
        lanesBox_->setVisible(lanes > 1);
    }
    updating_ = true;
    const int sel = c_->selectedLane();
    for (LaneStrip& s : laneStrips_) {
        const LaneSettings ls = c_->laneSettings(s.lane);
        const bool dragging = s.fader->underMouse() && (QApplication::mouseButtons() & Qt::LeftButton);
        if (pendingLane_ != s.lane && !dragging) {
            s.fader->setGain(ls.gain);
            s.db->setText(ls.gain <= 1e-4 ? QStringLiteral("-∞ dB")
                                          : QString("%1 dB").arg(20.0 * std::log10(ls.gain), 0, 'f', 1));
        }
        s.mute->setChecked(ls.muted);
        s.ref->setChecked(ls.reference);
        s.name->setChecked(s.lane == sel);
        s.fader->setAudible(!ls.muted);
    }
    updating_ = false;
}

void SoundPanel::addTrack(QGridLayout* g, int row, const QString& label, const std::string& track, int role,
                          const QString& key, const QString& tip) {
    auto* name = new QPushButton(label);
    name->setObjectName("channelName");
    name->setCheckable(true);
    name->setFocusPolicy(Qt::NoFocus);
    name->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    name->setMinimumWidth(fontMetrics().horizontalAdvance(tr("Metronome")) + 18);
    name->setToolTip(tr("Focus: hear only %1 (%2). Click again to hear every track.").arg(tip, key));
    auto* fader = new ChannelFader;
    fader->setRole(static_cast<ChannelFader::Role>(role));
    fader->setToolTip(tr("Volume of %1, with its level while playing.\nDrag (Shift: fine), double-click: 0 dB; "
                         "arrows or the wheel once clicked.").arg(tip));
    auto* db = new QLabel;
    db->setObjectName("dbReadout");
    db->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    db->setFixedWidth(fontMetrics().horizontalAdvance(QStringLiteral("-00.0 dB")) + 6);
    // No mute or solo buttons: the source buttons in the transport bar (Original / Tab / Both)
    // and the metronome button do that; a track that is not heard has a grey meter.
    g->addWidget(name, row, 0);
    g->addWidget(fader, row, 1);
    g->addWidget(db, row, 2);
    connect(fader, &ChannelFader::gainChanged, this, [this, track, db](double v) {
        db->setText(v <= 1e-4 ? QStringLiteral("-∞ dB") : QString("%1 dB").arg(20.0 * std::log10(v), 0, 'f', 1));
        if (!updating_) c_->setTrackGain(track, static_cast<float>(v));
    });
    connect(name, &QPushButton::clicked, this, [this, track] { c_->focusTrack(track); });
    strips_.push_back({track, fader, db, name});
}

void SoundPanel::updateMeters() {
    bool any = false;
    for (Strip& s : strips_) {
        s.fader->pushLevel(c_->isPlaying() ? c_->takeTrackPeak(s.track) : 0.f);
        any = any || s.fader->metering();
    }
    if (!c_->isPlaying() && !any) meterTimer_->stop();  // the bars have fallen: stop polling
}

Knob* SoundPanel::addKnob(QHBoxLayout* row, const QString& name, double lo, double hi,
                          std::function<double&(SoundSettings&)> field, std::function<QString(double)> format,
                          const QString& tip, std::function<double(double)> toKnob,
                          std::function<double(double)> fromKnob) {
    if (!toKnob) toKnob = [](double x) { return x; };
    if (!fromKnob) fromKnob = [](double x) { return x; };
    SoundSettings defaults;
    auto* k = new Knob(name, lo, hi, toKnob(field(defaults)));
    k->setDiameter(32);  // a little smaller than the default: the panel fits without scrolling
    k->setFormatter(std::move(format));
    k->setToolTip(tip + tr("\n\nDrag up or right (Shift: fine). Double-click: default."));
    row->addWidget(k, 1);
    controls_.push_back({k, std::move(field), std::move(toKnob), std::move(fromKnob)});
    connect(k, &Knob::valueChanged, this, [this] {
        if (!updating_) apply();
    });
    return k;
}

void SoundPanel::updatePresetBoxes(const SoundSettings& s) {
    tonePreset_->setCurrentIndex(presetIndex(s, false));
    reverbPreset_->setCurrentIndex(presetIndex(s, true));
    // The user's sound preset that is exactly the current sound, else Custom.
    int sound = 0;
    for (size_t i = 0; i < userSounds_.size(); ++i) {
        SoundSettings p = userSounds_[i].settings;
        const int profile = c_->voiceNames().indexOf(userSounds_[i].voice);
        p.profile = profile >= 0 ? profile : s.profile;
        if (p == s) sound = static_cast<int>(i) + 1;
    }
    soundPreset_->setCurrentIndex(sound);
    refreshEffects(s);
    updatePresetButtons();
}

void SoundPanel::rebuildUserPresets() {
    const SoundSettings now = c_->sound();
    userSounds_.clear();
    for (const QString& name : userPresetNames(PresetKind::Sound))
        if (auto p = loadUserPreset(PresetKind::Sound, name, now)) userSounds_.push_back(*p);
    userEffects_.clear();
    for (const QString& name : userPresetNames(PresetKind::Effects))
        if (auto p = loadUserPreset(PresetKind::Effects, name, now)) userEffects_.push_back(*p);
    {
        const QSignalBlocker block(soundPreset_);
        soundPreset_->clear();
        soundPreset_->addItem(tr("Custom"), QString());
        for (const UserPreset& p : userSounds_) soundPreset_->addItem(p.name, p.name);
    }
    {
        const QSignalBlocker block(effectPreset_);
        effectPreset_->clear();
        effectPreset_->addItem(tr("Custom"), QString());
        for (size_t i = 0; i < effectPresets().size(); ++i)
            effectPreset_->addItem(QString::fromStdString(effectPresets()[i].name), QString("b:%1").arg(i));
        if (!userEffects_.empty()) effectPreset_->insertSeparator(effectPreset_->count());
        for (const UserPreset& p : userEffects_) effectPreset_->addItem(p.name, "u:" + p.name);
    }
    updatePresetBoxes(c_->sound());
}

QString SoundPanel::selectedUserPreset(PresetKind kind) const {
    if (kind == PresetKind::Sound) return soundPreset_->currentData().toString();
    const QString key = effectPreset_->currentData().toString();
    return key.startsWith("u:") ? key.mid(2) : QString();
}

void SoundPanel::addPresetButtons(QBoxLayout* row, PresetKind kind) {
    const bool sound = kind == PresetKind::Sound;
    auto* save = new QToolButton;
    save->setObjectName("presetButton");
    setIcon(save, "save");
    save->setIconSize(QSize(15, 15));
    save->setToolTip(sound ? tr("Save the sound as a preset: the guitar, its tone and envelope, the effects and the reverb")
                           : tr("Save the effects as an effect chain (it shows among the effect presets)"));
    auto* del = new QToolButton;
    del->setObjectName("presetButton");
    setIcon(del, "delete");
    del->setIconSize(QSize(15, 15));
    row->addWidget(save);
    row->addWidget(del);
    (sound ? saveSound_ : saveFx_) = save;
    (sound ? deleteSound_ : deleteFx_) = del;
    connect(save, &QToolButton::clicked, this, [this, kind] {
        const bool sound = kind == PresetKind::Sound;
        bool ok = false;
        const QString name =
            QInputDialog::getText(this, sound ? tr("Save Sound") : tr("Save Effect Chain"),
                                  sound ? tr("Name (the guitar, tone, envelope, effects and reverb are saved):")
                                        : tr("Name (the effects are saved):"),
                                  QLineEdit::Normal, selectedUserPreset(kind), &ok)
                .trimmed();
        if (!ok || name.isEmpty()) return;
        if (userPresetNames(kind).contains(name) &&
            QMessageBox::question(this, tr("Replace Preset"), tr("Replace “%1”?").arg(name)) != QMessageBox::Yes)
            return;
        UserPreset p;
        p.name = name;
        p.settings = c_->sound();
        if (sound) p.voice = c_->voiceNames().value(c_->sound().profile);
        saveUserPreset(kind, p);
        rebuildUserPresets();
        emit c_->status(tr("Saved “%1”").arg(name), 2500);
    });
    connect(del, &QToolButton::clicked, this, [this, kind] {
        const QString name = selectedUserPreset(kind);
        if (name.isEmpty() ||
            QMessageBox::question(this, tr("Delete Preset"), tr("Delete “%1”?").arg(name)) != QMessageBox::Yes)
            return;
        removeUserPreset(kind, name);
        rebuildUserPresets();
    });
}

// Delete works on a preset of your own; the save button lights up while what you hear is not
// one of your presets (or, for the effects, any preset).
void SoundPanel::updatePresetButtons() {
    for (const PresetKind kind : {PresetKind::Sound, PresetKind::Effects}) {
        const bool sound = kind == PresetKind::Sound;
        QToolButton* save = sound ? saveSound_ : saveFx_;
        QToolButton* del = sound ? deleteSound_ : deleteFx_;
        if (!save || !del) continue;
        const QString name = selectedUserPreset(kind);
        del->setEnabled(!name.isEmpty());
        del->setToolTip(name.isEmpty() ? tr("Delete the selected preset of your own (none is selected)")
                                       : tr("Delete “%1”").arg(name));
        const bool unsaved = (sound ? soundPreset_ : effectPreset_)->currentIndex() == 0;  // Custom
        if (save->property("unsaved").toBool() != unsaved) {
            save->setProperty("unsaved", unsaved);
            save->style()->unpolish(save);
            save->style()->polish(save);
        }
    }
}

void SoundPanel::refreshEffects(const SoundSettings& in) {
    SoundSettings s = in;
    int preset = 0;
    for (int i = 1; i < effectPreset_->count() && preset == 0; ++i) {
        const QString key = effectPreset_->itemData(i).toString();
        if (key.startsWith("b:")) {
            if (effectPresets()[static_cast<size_t>(key.mid(2).toInt())].settings == s.effects) preset = i;
        } else if (key.startsWith("u:")) {
            for (const UserPreset& p : userEffects_)
                if (p.name == key.mid(2) && p.settings.effects == s.effects) preset = i;
        }
    }
    effectPreset_->setCurrentIndex(preset);
    updatePresetButtons();
    const bool was = updating_;
    updating_ = true;
    for (FxUnit& u : fx_) {
        const bool on = u.on(s);
        u.power->setChecked(on);
        if (u.chip->property("fxOn").toBool() != on) {
            u.chip->setProperty("fxOn", on);  // lit in the theme's style sheet
            u.chip->style()->unpolish(u.chip);
            u.chip->style()->polish(u.chip);
        }
    }
    delaySync_->setCurrentIndex(std::clamp(s.effects.delaySync, 0, delaySync_->count() - 1));
    delayMode_->setCurrentIndex(std::clamp(s.effects.delayMode, 0, delayMode_->count() - 1));
    delayOffset_->setEnabled(s.effects.delayMode == 2);
    delayTime_->setEnabled(s.effects.delaySync == 0);
    delayTime_->setToolTip(s.effects.delaySync == 0
                               ? tr("Time between the echoes")
                               : tr("Synced to the tempo: %1 ms now (choose Free to set it here)")
                                     .arg(std::lround(1000 * delayTimeS(s.effects, c_->project().tempoMap.averageBpm()))));
    updating_ = was;
}

void SoundPanel::updateEnvelopeLabels(const SoundSettings& s) {
    envelope_->setTone(s.tone);
}

void SoundPanel::refresh(bool animate) {
    updating_ = true;
    bool anySolo = false;
    for (const Strip& s : strips_) anySolo = anySolo || c_->trackSoloed(s.track);
    for (Strip& s : strips_) {
        const double g = c_->trackGain(s.track);
        s.fader->setGain(g);
        s.db->setText(g <= 1e-4 ? QStringLiteral("-∞ dB") : QString("%1 dB").arg(20.0 * std::log10(g), 0, 'f', 1));
        s.name->setChecked(c_->trackFocused(s.track));
        // Heard at all? Mute, another track's solo, the source (Hear Original/Tab) or a metronome
        // that is off grey the meter.
        const PlaybackMode m = c_->mode();
        bool heard = !c_->trackMuted(s.track) && (!anySolo || c_->trackSoloed(s.track));
        if (s.track == track::kOriginal) heard = heard && m != PlaybackMode::Tab;
        if (s.track == track::kTab) heard = heard && m != PlaybackMode::Original;
        if (s.track == track::kMetronome) heard = heard && c_->metronome();
        s.fader->setAudible(heard);
    }
    SoundSettings s = c_->sound();
    profile_->setCurrentIndex(s.profile);
    for (Control& ctl : controls_) ctl.knob->setValue(ctl.toKnob(ctl.field(s)), animate);
    updatePresetBoxes(s);
    const bool on = s.reverb.enabled();
    power_->setChecked(on);
    for (QWidget* w : reverbParts_) w->setEnabled(on);
    if (on) lastMix_ = s.reverb.mix;
    reverbView_->setSettings(s.reverb);
    updateEnvelopeLabels(s);
    updating_ = false;
    if (!envelope_->hasNote() || !sameNote(s, rendered_)) envelopeDebounce_->start();
}

void SoundPanel::apply() {
    SoundSettings s = c_->sound();
    s.profile = profile_->currentIndex();
    for (Control& ctl : controls_) ctl.field(s) = ctl.fromKnob(ctl.knob->value());
    updating_ = true;
    c_->setSound(s);
    s = c_->sound();
    updatePresetBoxes(s);
    const bool on = s.reverb.enabled();
    power_->setChecked(on);
    for (QWidget* w : reverbParts_) w->setEnabled(on);
    if (on) lastMix_ = s.reverb.mix;
    updating_ = false;
    reverbView_->setSettings(s.reverb);
    updateEnvelopeLabels(s);
    if (!sameNote(s, rendered_)) envelopeDebounce_->start();
}

void SoundPanel::requestEnvelope() {
    if (envelopePending_) {  // one render at a time; the newest settings follow when it lands
        envelopeDebounce_->start();
        return;
    }
    const SoundSettings s = c_->sound();
    rendered_ = s;
    envelopePending_ = true;
    const unsigned gen = ++envelopeGen_;
    const double held = AmpEnvelopeView::heldFor(s.tone);
    c_->renderSoundPreview(s, held, this, [this, gen, held, release = s.tone.release](std::vector<float> mono, int rate) {
        envelopePending_ = false;
        if (gen != envelopeGen_) return;
        envelope_->setNote(std::move(mono), rate, held, release);
        if (!sameNote(c_->sound(), rendered_)) envelopeDebounce_->start();
    });
}

}  // namespace fl::ui
