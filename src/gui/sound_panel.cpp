#include "gui/sound_panel.h"

#include <QApplication>
#include <QComboBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <cmath>

#include "gui/controller.h"
#include "gui/knob.h"
#include "gui/sound_views.h"

namespace fl::ui {

namespace {

// The same titled card as the other side panels (panels.cpp).
QVBoxLayout* addCard(QVBoxLayout* parent, const QString& title) {
    auto* card = new QFrame;
    card->setObjectName("card");
    auto* v = new QVBoxLayout(card);
    v->setContentsMargins(12, 10, 12, 12);
    v->setSpacing(8);
    auto* l = new QLabel(title.toUpper());
    l->setObjectName("section");
    l->setMinimumWidth(10);
    v->addWidget(l);
    parent->addWidget(card);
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
    b->setFixedWidth(24);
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
           x.detune == y.detune;
}

}  // namespace

SoundPanel::SoundPanel(Controller* c, QWidget* parent) : QWidget(parent), c_(c) {
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(10);

    // ---- Mix: a channel strip per track (fader with a live meter, dB, mute, solo)
    QVBoxLayout* card = addCard(v, tr("Mix"));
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
    auto* hint = new QLabel(tr("Click a name or Alt+1/2/3 to hear only that track · Alt+Shift+1/2/3 mute · "
                               "Alt+0 all on"));
    hint->setObjectName("mixHint");
    hint->setWordWrap(true);
    card->addWidget(hint);
    meterTimer_ = new QTimer(this);
    meterTimer_->setInterval(33);
    connect(meterTimer_, &QTimer::timeout, this, &SoundPanel::updateMeters);
    connect(c_, &Controller::playStateChanged, this, [this] {
        if (c_->isPlaying()) meterTimer_->start();
    });

    // ---- Guitar sound
    card = addCard(v, tr("Guitar sound"));
    auto* f = form();
    profile_ = combo(tr("The guitar that plays the tab. The sampled guitars are recordings of real "
                        "guitars (GeneralUser GS); the synth ones are the built-in physical model."));
    profile_->addItems(c_->voiceNames());
    connect(profile_, &QComboBox::activated, this, [this] { apply(); });
    f->addRow(tr("Instrument"), profile_);
    tonePreset_ = combo(tr("Starting points for the tone knobs below"));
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
    f->addRow(tr("Preset"), tonePreset_);
    card->addLayout(f);

    envelope_ = new EnvelopeView;
    card->addWidget(envelope_);
    connect(envelope_, &EnvelopeView::zoneDragged, this, [this](int zone, double fraction) {
        Knob* k = zone == EnvelopeView::Attack ? attack_ : zone == EnvelopeView::Sustain ? sustain_ : release_;
        if (k) k->nudge(fraction);
    });
    connect(envelope_, &EnvelopeView::auditionRequested, this, [this] {
        if (envelope_->hasNote()) c_->auditionPreview(envelope_->note(), envelope_->rate());
    });

    QHBoxLayout* row = knobRow();
    Knob* tone = addKnob(row, tr("Tone"), -1, 1, [](SoundSettings& s) -> double& { return s.tone.tone; }, signedPct,
                         tr("Round and warm (darker strings, softer top end) ... bright and crisp"));
    tone->setBipolar(true);
    attack_ = addKnob(row, tr("Attack"), 0, 1, [](SoundSettings& s) -> double& { return s.tone.attack; }, pct,
                      tr("How the string is plucked: the flesh of a finger (round onset) ... a pick or nail "
                         "(clicky, bright)"));
    addKnob(row, tr("Body"), 0, 1, [](SoundSettings& s) -> double& { return s.tone.body; }, pct,
            tr("Resonance of the guitar body: thin ... full"));
    sustain_ = addKnob(row, tr("Sustain"), 0.5, 1.6, [](SoundSettings& s) -> double& { return s.tone.sustain; }, times,
                       tr("How long the strings ring while the note is held: short ... long"));
    // Release works on a log scale: x0.25 ... x1 (the middle) ... x4.
    release_ = addKnob(
        row, tr("Release"), -2, 2, [](SoundSettings& s) -> double& { return s.tone.release; },
        [](double x) { return times(std::pow(2.0, x)); },
        tr("How long a string keeps sounding after the note ends: choked at once (x0.25) ... rings on (x4)"),
        [](double v) { return std::log2(std::max(v, 1e-3)); }, [](double k) { return std::pow(2.0, k); });
    release_->setFormatter([](double k) { return times(std::pow(2.0, k)); });
    card->addLayout(row);

    auto* feel = new QLabel(tr("FEEL"));
    feel->setObjectName("subsection");
    feel->setToolTip(tr("How human the playing is"));
    card->addWidget(feel);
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

    auto* reset = new QPushButton(tr("Reset Sound"));
    reset->setToolTip(tr("Back to the default tone and reverb (keeps the instrument)"));
    connect(reset, &QPushButton::clicked, this, [this] {
        SoundSettings s;
        s.profile = c_->sound().profile;
        updating_ = true;
        c_->setSound(s);
        updating_ = false;
        refresh(true);
    });
    card->addWidget(reset);

    // ---- Reverb: a small plug-in
    auto* module = new ReverbModule;
    auto* mv = new QVBoxLayout(module);
    mv->setContentsMargins(14, 10, 14, 12);
    mv->setSpacing(8);
    auto* head = new QHBoxLayout;
    head->setSpacing(6);
    power_ = new PowerButton;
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
    v->addWidget(module);

    envelopeDebounce_ = new QTimer(this);
    envelopeDebounce_->setSingleShot(true);
    envelopeDebounce_->setInterval(40);
    connect(envelopeDebounce_, &QTimer::timeout, this, &SoundPanel::requestEnvelope);

    connect(c_, &Controller::playbackSettingsChanged, this, [this] {
        if (!updating_) refresh(true);
    });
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
    auto* mute = toggle("M", tr("Mute %1 (%2)").arg(tip, QStringLiteral("Alt+Shift+") + key.right(1)));
    mute->setObjectName("muteButton");
    auto* solo = toggle("S", tr("Solo %1 (several tracks can be soloed; click the name to hear only this one)").arg(tip));
    solo->setObjectName("soloButton");
    g->addWidget(name, row, 0);
    g->addWidget(fader, row, 1);
    g->addWidget(db, row, 2);
    g->addWidget(mute, row, 3);
    g->addWidget(solo, row, 4);
    connect(fader, &ChannelFader::gainChanged, this, [this, track, db](double v) {
        db->setText(v <= 1e-4 ? QStringLiteral("-∞ dB") : QString("%1 dB").arg(20.0 * std::log10(v), 0, 'f', 1));
        if (!updating_) c_->setTrackGain(track, static_cast<float>(v));
    });
    connect(name, &QPushButton::clicked, this, [this, track] { c_->focusTrack(track); });
    connect(mute, &QToolButton::toggled, this, [this, track](bool on) {
        if (!updating_) c_->setTrackMuted(track, on);
    });
    connect(solo, &QToolButton::toggled, this, [this, track](bool on) {
        if (!updating_) c_->setTrackSoloed(track, on);
    });
    strips_.push_back({track, fader, db, name, mute, solo});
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
}

void SoundPanel::updateEnvelopeLabels(const SoundSettings& s) {
    envelope_->setZoneValues(pct(s.tone.attack), times(s.tone.sustain), times(s.tone.release));
}

void SoundPanel::refresh(bool animate) {
    updating_ = true;
    bool anySolo = false;
    for (const Strip& s : strips_) anySolo = anySolo || c_->trackSoloed(s.track);
    for (Strip& s : strips_) {
        const double g = c_->trackGain(s.track);
        s.fader->setGain(g);
        s.db->setText(g <= 1e-4 ? QStringLiteral("-∞ dB") : QString("%1 dB").arg(20.0 * std::log10(g), 0, 'f', 1));
        s.mute->setChecked(c_->trackMuted(s.track));
        s.solo->setChecked(c_->trackSoloed(s.track));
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
    c_->renderSoundPreview(s, EnvelopeView::kHeldS, this, [this, gen](std::vector<float> mono, int rate) {
        envelopePending_ = false;
        if (gen != envelopeGen_) return;
        envelope_->setNote(std::move(mono), rate);
        if (!sameNote(c_->sound(), rendered_)) envelopeDebounce_->start();
    });
}

}  // namespace fl::ui
