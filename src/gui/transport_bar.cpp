#include "gui/transport_bar.h"

#include <QButtonGroup>
#include <QComboBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QSignalBlocker>
#include <QSlider>
#include <QToolButton>
#include <QWidgetAction>
#include <cmath>

#include "gui/controller.h"
#include "gui/icons.h"
#include "gui/sound_dialog.h"
#include "gui/theme.h"
#include "playback/karplus.h"

namespace fl::ui {

namespace {
QToolButton* toolButton(const QString& iconName, const QString& tip, bool checkable = false) {
    auto* b = new QToolButton;
    setIcon(b, iconName);
    b->setIconSize(QSize(18, 18));
    b->setToolTip(tip);
    b->setCheckable(checkable);
    b->setAutoRaise(true);
    return b;
}
QToolButton* textButton(const QString& text, const QString& tip) {
    auto* b = new QToolButton;
    b->setText(text);
    b->setToolTip(tip);
    b->setToolButtonStyle(Qt::ToolButtonTextOnly);
    b->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    return b;
}
QFrame* vline() {
    auto* f = new QFrame;
    f->setFixedWidth(1);
    f->setStyleSheet(QString("background:%1;").arg(colors().border.name()));
    return f;
}
}  // namespace

TransportBar::TransportBar(Controller* c, QWidget* parent) : QFrame(parent), c_(c) {
    setObjectName("transport");
    auto* h = new QHBoxLayout(this);
    h->setContentsMargins(8, 2, 8, 2);
    h->setSpacing(4);

    play_ = toolButton("play", tr("Play / Pause (Space)"));
    play_->setIconSize(QSize(22, 22));
    connect(play_, &QToolButton::clicked, c_, &Controller::togglePlay);
    auto* stop = toolButton("stop", tr("Stop and return (Shift+Space)"));
    connect(stop, &QToolButton::clicked, c_, &Controller::stop);
    loop_ = toolButton("loop", tr("Loop the selected range (L) — right-drag in the waveform to set it"), true);
    connect(loop_, &QToolButton::toggled, c_, &Controller::setLoopEnabled);
    h->addWidget(play_);
    h->addWidget(stop);
    h->addWidget(loop_);

    // Position: bar.beat and time side by side, then tempo and metre.
    bars_ = new QLabel("1.1");
    bars_->setObjectName("lcd");
    bars_->setFixedWidth(fontMetrics().horizontalAdvance("0000.0") + 14);
    bars_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    time_ = new QLabel("0:00.00");
    time_->setObjectName("muted");
    time_->setFixedWidth(fontMetrics().horizontalAdvance("00:00.00") + 6);
    tempo_ = new QLabel;
    tempo_->setObjectName("muted");
    tempo_->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
    h->addWidget(bars_);
    h->addWidget(time_);
    h->addWidget(tempo_);
    h->addWidget(vline());

    // Source selector
    auto* group = new QButtonGroup(this);
    const QString names[4] = {tr("Original"), tr("Tab"), tr("Both"), tr("A/B")};
    const QString tips[4] = {tr("Hear the recording only (1)"), tr("Hear the tab played by the guitar (2)"),
                             tr("Hear recording and tab together (3)"),
                             tr("Alternate between recording and tab on every loop pass, or every 2 bars (4)")};
    for (int i = 0; i < 4; ++i) {
        modes_[i] = textButton(names[i], tips[i]);
        modes_[i]->setCheckable(true);
        group->addButton(modes_[i], i);
        h->addWidget(modes_[i]);
    }
    connect(group, &QButtonGroup::idClicked, this, [this](int id) { c_->setMode(static_cast<PlaybackMode>(id)); });
    hearing_ = new QLabel;
    hearing_->hide();  // only in A/B mode
    h->addWidget(hearing_);
    h->addWidget(vline());

    metronome_ = toolButton("metronome", tr("Metronome (M)"), true);
    connect(metronome_, &QToolButton::toggled, c_, &Controller::setMetronome);
    h->addWidget(metronome_);
    speed_ = new QComboBox;
    for (int pct : {50, 60, 70, 75, 80, 90, 100, 110, 125}) speed_->addItem(QString("%1 %").arg(pct), pct / 100.0);
    speed_->setToolTip(tr("Playback speed — the recording is time-stretched without changing pitch"));
    speed_->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    connect(speed_, &QComboBox::activated, this, [this] { c_->setSpeed(speed_->currentData().toDouble()); });
    h->addWidget(speed_);

    // Mix: per-track volume, mute and solo, and the metronome level, in a popup.
    auto* mix = textButton(tr("Mix"), tr("Volume, mute and solo of the recording and the tab; metronome volume"));
    mix->setPopupMode(QToolButton::InstantPopup);
    auto* mixMenu = new QMenu(mix);
    auto* panel = new QWidget;
    auto* grid = new QVBoxLayout(panel);
    grid->setContentsMargins(10, 8, 10, 8);
    grid->setSpacing(6);
    grid->addWidget(trackStrip(tr("Recording"), track::kOriginal, tr("Recording volume")));
    grid->addWidget(trackStrip(tr("Tab"), track::kTab, tr("Tab playback volume")));
    {
        auto* row = new QWidget;
        auto* rh = new QHBoxLayout(row);
        rh->setContentsMargins(0, 0, 0, 0);
        auto* l = new QLabel(tr("Metronome"));
        l->setObjectName("muted");
        l->setFixedWidth(72);
        auto* click = new QSlider(Qt::Horizontal);
        click->setRange(0, 100);
        click->setValue(static_cast<int>(c_->trackGain(track::kMetronome) * 100));
        click->setFixedWidth(120);
        click->setToolTip(tr("Metronome volume"));
        connect(click, &QSlider::valueChanged, this, [this](int v) { c_->setTrackGain(track::kMetronome, v / 100.f); });
        rh->addWidget(l);
        rh->addWidget(click);
        rh->addStretch(1);
        grid->addWidget(row);
    }
    auto* act = new QWidgetAction(mixMenu);
    act->setDefaultWidget(panel);
    mixMenu->addAction(act);
    mix->setMenu(mixMenu);
    h->addWidget(mix);

    sound_ = textButton(tr("Sound…"), {});
    connect(sound_, &QToolButton::clicked, this, [this] {
        if (!soundDialog_) soundDialog_ = new SoundDialog(c_, window());
        soundDialog_->show();
        soundDialog_->raise();
        soundDialog_->activateWindow();
    });
    h->addWidget(sound_);
    h->addStretch(1);

    connect(c_, &Controller::playStateChanged, this, &TransportBar::refresh);
    connect(c_, &Controller::playbackSettingsChanged, this, &TransportBar::refresh);
    connect(c_, &Controller::projectChanged, this, &TransportBar::refresh);
    connect(c_, &Controller::positionChanged, this, &TransportBar::updatePosition);
    refresh();
    updatePosition(0);
}

QWidget* TransportBar::trackStrip(const QString& label, const std::string& track, const QString& tip) {
    auto* w = new QWidget;
    auto* h = new QHBoxLayout(w);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(4);
    auto* l = new QLabel(label);
    l->setObjectName("muted");
    l->setFixedWidth(72);
    h->addWidget(l);
    auto* slider = new QSlider(Qt::Horizontal);
    slider->setRange(0, 125);
    slider->setValue(static_cast<int>(c_->trackGain(track) * 100));
    slider->setFixedWidth(120);
    slider->setToolTip(tip);
    connect(slider, &QSlider::valueChanged, this, [this, track](int v) { c_->setTrackGain(track, v / 100.f); });
    h->addWidget(slider);
    auto* mute = new QToolButton;
    mute->setText("M");
    mute->setCheckable(true);
    mute->setChecked(c_->trackMuted(track));
    mute->setToolTip(tr("Mute"));
    connect(mute, &QToolButton::toggled, this, [this, track](bool on) { c_->setTrackMuted(track, on); });
    auto* solo = new QToolButton;
    solo->setText("S");
    solo->setCheckable(true);
    solo->setChecked(c_->trackSoloed(track));
    solo->setToolTip(tr("Solo"));
    connect(solo, &QToolButton::toggled, this, [this, track](bool on) { c_->setTrackSoloed(track, on); });
    h->addWidget(mute);
    h->addWidget(solo);
    return w;
}

void TransportBar::refresh() {
    const bool playing = c_->isPlaying();
    setIcon(play_, playing ? "pause" : "play");
    {
        const QSignalBlocker b(loop_);
        loop_->setChecked(c_->loopEnabled());
        loop_->setEnabled(c_->loopRange().has_value());
    }
    {
        const QSignalBlocker b(metronome_);
        metronome_->setChecked(c_->metronome());
    }
    for (int i = 0; i < 4; ++i) modes_[i]->setChecked(static_cast<int>(c_->mode()) == i);
    speed_->setCurrentIndex(speed_->findData(c_->speed()));
    if (speed_->currentIndex() < 0) speed_->setCurrentIndex(6);
    const QStringList voices = c_->voiceNames();
    const int v = c_->voice();
    sound_->setToolTip(tr("Guitar (%1), tone and reverb of the tab playback")
                           .arg(v >= 0 && v < voices.size() ? voices[v] : QString()));
    const Palette& pal = colors();
    if (c_->mode() == PlaybackMode::AB) {
        const bool tab = c_->abHearingTab();
        hearing_->setText(tab ? tr("▶ Tab") : tr("▶ Original"));
        hearing_->setStyleSheet(QString("color:%1;font-weight:600;").arg((tab ? pal.accent : pal.info).name()));
        hearing_->show();
    } else {
        hearing_->hide();
    }
    const auto& p = c_->project();
    tempo_->setText(QString("♩ = %1  %2").arg(p.tempoMap.averageBpm(), 0, 'f', 1).arg(QString::fromStdString(p.tempoMap.timeSignature().toString())));
}

void TransportBar::updatePosition(double s) {
    const auto& p = c_->project();
    const double ticks = p.tempoMap.secondsToTicks(s);
    const TimeSignature ts = p.tempoMap.timeSignature();
    if (ticks < 0) {
        bars_->setText("–");
    } else {
        const long t = static_cast<long>(ticks);
        const long bar = t / ts.ticksPerBar() + 1;
        const long beat = (t % ts.ticksPerBar()) / ts.ticksPerBeat() + 1;
        bars_->setText(QString("%1.%2").arg(bar).arg(beat));
    }
    const int m = static_cast<int>(s) / 60;
    time_->setText(QString("%1:%2").arg(m).arg(s - m * 60, 5, 'f', 2, QChar('0')));
}

}  // namespace fl::ui
