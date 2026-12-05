#include "gui/sound_dialog.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QVBoxLayout>
#include <cmath>

#include "gui/controller.h"
#include "playback/karplus.h"

namespace fl::ui {

namespace {

constexpr int kSteps = 100;

QLabel* sectionLabel(const QString& t) {
    auto* l = new QLabel(t.toUpper());
    l->setObjectName("section");
    return l;
}

// Both forms share one label column width so the sliders line up.
QLabel* rowLabel(const QString& t) {
    auto* l = new QLabel(t);
    l->setMinimumWidth(78);
    return l;
}

QString pct(double v) { return QString("%1 %").arg(std::lround(v * 100)); }
QString signedPct(double v) {
    const long p = std::lround(v * 100);
    return p == 0 ? QStringLiteral("0") : QString("%1%2").arg(p > 0 ? "+" : "").arg(p);
}

}  // namespace

SoundDialog::SoundDialog(Controller* c, QWidget* parent) : QDialog(parent), c_(c) {
    setWindowTitle(tr("Sound"));
    setModal(false);
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(16, 14, 16, 14);
    v->setSpacing(10);

    v->addWidget(sectionLabel(tr("Guitar")));
    auto* f = new QFormLayout;
    f->setHorizontalSpacing(12);
    f->setVerticalSpacing(8);
    profile_ = new QComboBox;
    profile_->addItems(c_->voiceNames());
    profile_->setToolTip(tr("The guitar that plays the tab. The sampled guitars are recordings of real "
                            "guitars (GeneralUser GS); the synth ones are the built-in physical model."));
    connect(profile_, &QComboBox::activated, this, [this] { apply(); });
    f->addRow(rowLabel(tr("Instrument")), profile_);
    tonePreset_ = new QComboBox;
    tonePreset_->addItem(tr("Custom"));
    for (const auto& p : tonePresets()) tonePreset_->addItem(QString::fromStdString(p.name));
    tonePreset_->setToolTip(tr("Starting points for the tone controls below"));
    connect(tonePreset_, &QComboBox::activated, this, [this](int i) {
        if (i <= 0) return;
        SoundSettings s = c_->sound();
        s.tone = tonePresets()[static_cast<size_t>(i - 1)].settings;
        c_->setSound(s);
        refresh();
    });
    f->addRow(rowLabel(tr("Preset")), tonePreset_);
    addSlider(f, tr("Tone"), tr("Round"), tr("Bright"), -1, 1, [](SoundSettings& s) -> double& { return s.tone.tone; },
              signedPct, tr("Round and warm (darker strings, softer top end) ... bright and crisp"));
    addSlider(f, tr("Attack"), tr("Finger"), tr("Pick"), 0, 1, [](SoundSettings& s) -> double& { return s.tone.attack; },
              pct, tr("How the string is plucked: the flesh of a finger (round onset) ... a pick or nail (clicky, bright)"));
    addSlider(f, tr("Body"), tr("Thin"), tr("Full"), 0, 1, [](SoundSettings& s) -> double& { return s.tone.body; }, pct,
              tr("Resonance of the guitar body"));
    addSlider(f, tr("Sustain"), tr("Short"), tr("Long"), 0.5, 1.6,
              [](SoundSettings& s) -> double& { return s.tone.sustain; },
              [](double x) { return QString("x%1").arg(x, 0, 'f', 2); }, tr("How long the strings ring"));
    addSlider(f, tr("Variation"), tr("Exact"), tr("Loose"), 0, 1,
              [](SoundSettings& s) -> double& { return s.tone.variation; }, pct,
              tr("Every pluck is slightly different (pick position, tuning, brightness, level), like a real "
                 "player and a sample set played round-robin. 0 = every note identical."));
    addSlider(f, tr("Dynamics"), tr("Even"), tr("Full"), 0, 1,
              [](SoundSettings& s) -> double& { return s.tone.dynamics; }, pct,
              tr("How much each note's velocity (from the analysis or the inspector) changes loudness and "
                 "brightness. Even = all notes about equally loud."));
    addSlider(f, tr("Detune"), tr("In tune"), tr("Loose"), 0, 1,
              [](SoundSettings& s) -> double& { return s.tone.detune; }, pct,
              tr("A real guitar is never perfectly in tune: every string is a few cents off, fretted "
                 "notes are a little sharp, and a pluck starts sharp and settles. 0 = exact pitch."));
    addSlider(f, tr("Strum"), tr("Together"), tr("Spread"), 0, 1,
              [](SoundSettings& s) -> double& { return s.tone.strum; }, pct,
              tr("The strings of a chord sound a few milliseconds apart, low to high on a downstroke "
                 "and high to low on an upstroke. 0 = all strings at once."));
    addSlider(f, tr("Timing"), tr("Tight"), tr("Human"), 0, 1,
              [](SoundSettings& s) -> double& { return s.tone.timing; }, pct,
              tr("Onsets wander a few milliseconds around the grid, like a player and unlike a "
                 "sequencer. 0 = exactly on the grid."));
    v->addLayout(f);

    auto* line = new QFrame;
    line->setFrameShape(QFrame::HLine);
    line->setObjectName("hline");
    v->addWidget(line);

    v->addWidget(sectionLabel(tr("Reverb")));
    auto* g = new QFormLayout;
    g->setHorizontalSpacing(12);
    g->setVerticalSpacing(8);
    reverbPreset_ = new QComboBox;
    reverbPreset_->addItem(tr("Custom"));
    for (const auto& p : reverbPresets()) reverbPreset_->addItem(QString::fromStdString(p.name));
    connect(reverbPreset_, &QComboBox::activated, this, [this](int i) {
        if (i <= 0) return;
        SoundSettings s = c_->sound();
        s.reverb = reverbPresets()[static_cast<size_t>(i - 1)].settings;
        c_->setSound(s);
        refresh();
    });
    g->addRow(rowLabel(tr("Room")), reverbPreset_);
    addSlider(g, tr("Amount"), tr("Dry"), tr("Wet"), 0, 1, [](SoundSettings& s) -> double& { return s.reverb.mix; },
              pct, tr("How much reverb is mixed in (0 = off)"));
    addSlider(g, tr("Size"), tr("Small"), tr("Large"), 0, 1, [](SoundSettings& s) -> double& { return s.reverb.size; },
              pct, tr("Room size: how long the reverb lasts"));
    addSlider(g, tr("Damping"), tr("Bright"), tr("Dark"), 0, 1,
              [](SoundSettings& s) -> double& { return s.reverb.damping; }, pct,
              tr("How quickly the high frequencies of the reverb die away"));
    addSlider(g, tr("Pre-delay"), tr("0 ms"), tr("100 ms"), 0, 100,
              [](SoundSettings& s) -> double& { return s.reverb.preDelayMs; },
              [](double x) { return QString("%1 ms").arg(std::lround(x)); },
              tr("Gap between the note and the start of the reverb (keeps the attack clear)"));
    addSlider(g, tr("Width"), tr("Mono"), tr("Wide"), 0, 1, [](SoundSettings& s) -> double& { return s.reverb.width; },
              pct, tr("Stereo width of the reverb"));
    v->addLayout(g);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    auto* reset = buttons->addButton(tr("Reset"), QDialogButtonBox::ResetRole);
    connect(reset, &QPushButton::clicked, this, [this] {
        SoundSettings s;
        s.profile = c_->sound().profile;
        c_->setSound(s);
        refresh();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::close);
    v->addWidget(buttons);

    connect(c_, &Controller::playbackSettingsChanged, this, [this] {
        if (!updating_) refresh();
    });
    refresh();
    setMinimumWidth(420);
}

QSlider* SoundDialog::addSlider(QFormLayout* f, const QString& label, const QString& left, const QString& right,
                                double lo, double hi, std::function<double&(SoundSettings&)> field,
                                std::function<QString(double)> format, const QString& tip) {
    auto* row = new QWidget;
    auto* h = new QHBoxLayout(row);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(6);
    auto* l = new QLabel(left);
    l->setObjectName("muted");
    l->setMinimumWidth(44);
    auto* r = new QLabel(right);
    r->setObjectName("muted");
    r->setMinimumWidth(44);
    auto* slider = new QSlider(Qt::Horizontal);
    slider->setRange(0, kSteps);
    slider->setToolTip(tip);
    auto* value = new QLabel;
    value->setMinimumWidth(48);
    value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    h->addWidget(l);
    h->addWidget(slider, 1);
    h->addWidget(r);
    h->addWidget(value);
    auto* name = rowLabel(label);
    name->setToolTip(tip);
    f->addRow(name, row);
    controls_.push_back({slider, value, std::move(field), lo, hi, std::move(format)});
    connect(slider, &QSlider::valueChanged, this, [this] {
        if (!updating_) apply();
    });
    return slider;
}

void SoundDialog::refresh() {
    updating_ = true;
    SoundSettings s = c_->sound();
    profile_->setCurrentIndex(s.profile);
    for (Control& ctl : controls_) {
        const double x = ctl.field(s);
        const QSignalBlocker b(ctl.slider);
        ctl.slider->setValue(static_cast<int>(std::lround((x - ctl.lo) / (ctl.hi - ctl.lo) * kSteps)));
        ctl.value->setText(ctl.format(x));
    }
    int tp = 0, rp = 0;
    for (size_t i = 0; i < tonePresets().size(); ++i)
        if (tonePresets()[i].settings == s.tone) tp = static_cast<int>(i) + 1;
    for (size_t i = 0; i < reverbPresets().size(); ++i)
        if (reverbPresets()[i].settings == s.reverb) rp = static_cast<int>(i) + 1;
    tonePreset_->setCurrentIndex(tp);
    reverbPreset_->setCurrentIndex(rp);
    updating_ = false;
}

void SoundDialog::apply() {
    SoundSettings s = c_->sound();
    s.profile = profile_->currentIndex();
    for (Control& ctl : controls_) {
        const double x = ctl.lo + (ctl.hi - ctl.lo) * ctl.slider->value() / kSteps;
        ctl.field(s) = x;
        ctl.value->setText(ctl.format(x));
    }
    updating_ = true;
    c_->setSound(s);
    updating_ = false;
    int tp = 0, rp = 0;
    for (size_t i = 0; i < tonePresets().size(); ++i)
        if (tonePresets()[i].settings == s.tone) tp = static_cast<int>(i) + 1;
    for (size_t i = 0; i < reverbPresets().size(); ++i)
        if (reverbPresets()[i].settings == s.reverb) rp = static_cast<int>(i) + 1;
    tonePreset_->setCurrentIndex(tp);
    reverbPreset_->setCurrentIndex(rp);
}

}  // namespace fl::ui
