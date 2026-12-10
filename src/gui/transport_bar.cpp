#include "gui/transport_bar.h"

#include <QAction>
#include <QButtonGroup>
#include <QCheckBox>
#include <QFormLayout>
#include <QMenu>
#include <QSlider>
#include <QWidgetAction>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPixmap>
#include <QTimer>
#include <QSignalBlocker>
#include <QStyle>
#include <QToolButton>
#include <algorithm>
#include <cmath>

#include "gui/controller.h"
#include "gui/icons.h"
#include "gui/motion.h"
#include "gui/recorder.h"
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
// The play button while audio loads: the play (or pause) symbol inside a turning ring.
QIcon loadingIcon(const QString& base, int angle, bool pending) {
    const qreal dpr = 2.0;
    QPixmap pm(QSize(22, 22) * dpr);
    pm.fill(Qt::transparent);
    pm.setDevicePixelRatio(dpr);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    icon(base).paint(&p, QRect(5, 5, 12, 12));
    QColor ring = pending ? colors().accent : colors().textMuted;
    QColor track = ring;
    track.setAlpha(50);
    p.setPen(QPen(track, 2.0));
    p.drawEllipse(QRectF(1.5, 1.5, 19, 19));
    p.setPen(QPen(ring, 2.0, Qt::SolidLine, Qt::RoundCap));
    p.drawArc(QRectF(1.5, 1.5, 19, 19), -angle * 16, 100 * 16);
    return QIcon(pm);
}

QToolButton* actionButton(QAction* a) {
    auto* b = new QToolButton;
    b->setDefaultAction(a);
    b->setIconSize(QSize(18, 18));
    b->setAutoRaise(true);
    b->setToolButtonStyle(Qt::ToolButtonIconOnly);
    return b;
}

QFrame* vline() {
    auto* f = new QFrame;
    f->setFixedWidth(1);
    f->setObjectName("vline");  // coloured by the theme
    return f;
}

// The input level in the record menu: a thin bar, red near clipping.
class LevelMeter : public QWidget {
public:
    explicit LevelMeter(Recorder* r) : r_(r) {
        setFixedHeight(8);
        setMinimumWidth(160);
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF all = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        p.setPen(Qt::NoPen);
        p.setBrush(colors().window);  // darker than the menu around it
        p.drawRoundedRect(all, 3, 3);
        // A dB scale (-60 ... 0 dB) reads like a mixer meter.
        const float lv = r_->level();
        const double db = lv > 1e-6f ? 20.0 * std::log10(lv) : -60.0;
        const double f = std::clamp((db + 60.0) / 60.0, 0.0, 1.0);
        QRectF bar = all;
        bar.setWidth(all.width() * f);
        p.setBrush(r_->clipping() ? colors().record : db > -6.0 ? colors().midConfidence : colors().accent);
        p.drawRoundedRect(bar, 3, 3);
    }

private:
    Recorder* r_;
};

// The record button's menu: input, channel, boost, level, count-in and where the take goes.
// It sits in a QWidgetAction so the controls stay open while they are used.
class RecordPanel : public QWidget {
public:
    explicit RecordPanel(Controller* c) : c_(c), r_(c->recorder()) {
        auto* form = new QFormLayout(this);
        form->setContentsMargins(12, 8, 12, 8);
        form->setHorizontalSpacing(10);
        form->setVerticalSpacing(6);
        auto* title = new QLabel(tr("RECORD"));
        title->setObjectName("subsection");
        form->addRow(title);

        // Where the take goes (arm a lane with the ring at its left in the timeline).
        target_ = new QLabel;
        target_->setWordWrap(true);
        form->addRow(tr("Into"), target_);

        device_ = new QComboBox;
        device_->setMinimumWidth(220);
        QObject::connect(device_, &QComboBox::activated, this, [this](int i) { r_->setInputDevice(i); });
        form->addRow(tr("Input"), device_);

        channel_ = new QComboBox;
        channel_->addItem(tr("Both channels (mix)"), static_cast<int>(InputChannel::Mix));
        channel_->addItem(tr("Left / input 1"), static_cast<int>(InputChannel::Left));
        channel_->addItem(tr("Right / input 2"), static_cast<int>(InputChannel::Right));
        channel_->setToolTip(tr("A guitar in input 1 of an audio interface is on the left channel only"));
        QObject::connect(channel_, &QComboBox::activated, this,
                         [this] { r_->setChannel(static_cast<InputChannel>(channel_->currentData().toInt())); });
        form->addRow(tr("Channel"), channel_);

        auto* boostRow = new QHBoxLayout;
        boost_ = new QSlider(Qt::Horizontal);
        boost_->setRange(0, 30);
        boost_->setToolTip(tr("Boost a quiet input (a guitar straight into the interface). Red on the meter: too loud."));
        boostText_ = new QLabel;
        boostText_->setMinimumWidth(44);
        QObject::connect(boost_, &QSlider::valueChanged, this, [this](int db) {
            r_->setBoostDb(db);
            boostText_->setText(tr("+%1 dB").arg(db));
        });
        boostRow->addWidget(boost_, 1);
        boostRow->addWidget(boostText_);
        form->addRow(tr("Boost"), boostRow);
        meter_ = new LevelMeter(r_);
        form->addRow(tr("Level"), meter_);
        QObject::connect(r_, &Recorder::levelChanged, meter_, qOverload<>(&QWidget::update));

        countIn_ = new QComboBox;
        countIn_->addItem(tr("Off"), 0);
        countIn_->addItem(tr("1 bar"), 1);
        countIn_->addItem(tr("2 bars"), 2);
        countIn_->setToolTip(tr("Clicks before the take starts at the playhead"));
        QObject::connect(countIn_, &QComboBox::activated, this, [this] { r_->setCountInBars(countIn_->currentData().toInt()); });
        form->addRow(tr("Count-in"), countIn_);

        playAlong_ = new QCheckBox(tr("Hear the song while recording"));
        QObject::connect(playAlong_, &QCheckBox::toggled, this, [this](bool on) { r_->setPlayAlong(on); });
        form->addRow(playAlong_);
        analyze_ = new QCheckBox(tr("Analyze the take when it is done"));
        QObject::connect(analyze_, &QCheckBox::toggled, this, [this](bool on) { r_->setAnalyzeAfter(on); });
        form->addRow(analyze_);
        auto* hint = new QLabel(tr("Space stops and keeps the take, Esc throws it away. Ctrl+Z removes a kept take."));
        hint->setObjectName("muted");
        hint->setWordWrap(true);
        form->addRow(hint);
    }

    void sync() {
        target_->setText(tr("%1 - arm another lane with the ring at its left").arg(r_->targetText()));
        {
            const QSignalBlocker b(device_);
            device_->clear();
            const QStringList names = r_->inputDevices();
            device_->addItems(names);
            if (names.isEmpty()) device_->addItem(tr("No recording device found"));
            device_->setCurrentIndex(std::clamp(r_->inputDevice(), 0, std::max(0, device_->count() - 1)));
        }
        const QSignalBlocker b1(channel_), b2(boost_), b3(countIn_), b4(playAlong_), b5(analyze_);
        channel_->setCurrentIndex(channel_->findData(static_cast<int>(r_->channel())));
        boost_->setValue(r_->boostDb());
        boostText_->setText(tr("+%1 dB").arg(r_->boostDb()));
        countIn_->setCurrentIndex(countIn_->findData(r_->countInBars()));
        playAlong_->setChecked(r_->playAlong());
        analyze_->setChecked(r_->analyzeAfter());
        const bool idle = !r_->active();
        for (QWidget* w : std::initializer_list<QWidget*>{device_, channel_, countIn_}) w->setEnabled(idle);
    }

private:
    Controller* c_;
    Recorder* r_;
    QLabel* target_;
    QComboBox *device_, *channel_, *countIn_;
    QSlider* boost_;
    QLabel* boostText_;
    LevelMeter* meter_;
    QCheckBox *playAlong_, *analyze_;
};
}  // namespace

TransportBar::TransportBar(Controller* c, QWidget* parent) : QFrame(parent), c_(c) {
    setObjectName("transport");
    auto* h = layout_ = new QHBoxLayout(this);
    h->setContentsMargins(8, 2, 8, 2);
    h->setSpacing(4);

    play_ = toolButton("play", tr("Play / Pause (Space)"));
    play_->setIconSize(QSize(22, 22));
    connect(play_, &QToolButton::clicked, c_, &Controller::togglePlay);
    auto* stop = toolButton("stop", tr("Stop and return (Shift+Space)"));
    connect(stop, &QToolButton::clicked, c_, &Controller::stop);
    loop_ = toolButton("loop", tr("Loop the selected range (Ctrl+Shift+L) — right-drag in the waveform to set it"), true);
    connect(loop_, &QToolButton::toggled, c_, &Controller::setLoopEnabled);
    // Record into the timeline: the button records from the playhead, its arrow opens the
    // input settings (no window of its own).
    record_ = toolButton("record", QString());
    record_->setObjectName("recordButton");
    record_->setPopupMode(QToolButton::MenuButtonPopup);
    auto* recordMenu = new QMenu(record_);
    auto* recordPanel = new RecordPanel(c_);
    auto* recordAction = new QWidgetAction(recordMenu);
    recordAction->setDefaultWidget(recordPanel);
    recordMenu->addAction(recordAction);
    record_->setMenu(recordMenu);
    connect(recordMenu, &QMenu::aboutToShow, this, [this, recordPanel] {
        recordPanel->sync();
        c_->recorder()->setMonitoring(true);  // the meter shows the input while the menu is open
    });
    connect(recordMenu, &QMenu::aboutToHide, this, [this] { c_->recorder()->setMonitoring(false); });
    connect(record_, &QToolButton::clicked, c_->recorder(), &Recorder::toggle);
    connect(c_->recorder(), &Recorder::stateChanged, this, &TransportBar::refreshRecord);
    connect(c_->recorder(), &Recorder::armChanged, this, &TransportBar::refreshRecord);
    h->addWidget(play_);
    h->addWidget(stop);
    h->addWidget(record_);
    h->addWidget(loop_);
    return_ = toolButton("return", tr("Return to start: stopping with Space puts the playhead back where playback "
                                      "started (as in FL Studio)"), true);
    connect(return_, &QToolButton::toggled, c_, &Controller::setReturnToStart);
    h->addWidget(return_);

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
    const QString tips[4] = {tr("Hear the recording only (Ctrl+1)"), tr("Hear the tab played by the guitar (Ctrl+2)"),
                             tr("Hear recording and tab together (Ctrl+3)"),
                             tr("Alternate between recording and tab on every loop pass, or every 2 bars (Ctrl+4)")};
    for (int i = 0; i < 4; ++i) {
        modes_[i] = textButton(names[i], tips[i]);
        modes_[i]->setCheckable(true);
        group->addButton(modes_[i], i);
        h->addWidget(modes_[i]);
    }
    connect(group, &QButtonGroup::idClicked, this, [this](int id) { c_->setMode(static_cast<PlaybackMode>(id)); });
    h->addWidget(vline());

    metronome_ = toolButton("metronome", tr("Metronome (Ctrl+K)"), true);
    connect(metronome_, &QToolButton::toggled, c_, &Controller::setMetronome);
    h->addWidget(metronome_);
    speed_ = new QComboBox;
    for (int pct : {50, 60, 70, 75, 80, 90, 100, 110, 125}) speed_->addItem(QString("%1 %").arg(pct), pct / 100.0);
    speed_->setToolTip(tr("Playback speed — the recording is time-stretched without changing pitch"));
    speed_->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    connect(speed_, &QComboBox::activated, this, [this] { c_->setSpeed(speed_->currentData().toDouble()); });
    h->addWidget(speed_);
    h->addWidget(vline());

    // Timeline audio: import into the timeline, split clips, analyse what is selected.
    auto* import = toolButton("import", tr("Import audio into the timeline (Ctrl+I) — a new lane when there is audio "
                                           "already.\nThen analyse all of it, a clip, a lane or a section you cut out."));
    connect(import, &QToolButton::clicked, this, &TransportBar::importRequested);
    h->addWidget(import);
    split_ = toolButton("scissors", tr("Split the clips under the playhead (S in the waveform).\n"
                                       "Only the selected lane, when one is selected."));
    connect(split_, &QToolButton::clicked, c_, [this] { c_->splitClips(); });
    h->addWidget(split_);
    analyze_ = toolButton("analyze", QString());
    analyze_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    analyze_->setObjectName("analyzeScope");
    connect(analyze_, &QToolButton::clicked, c_, [this] { c_->analyzeSelection(); });
    makeCompactable(analyze_);
    h->addWidget(analyze_);

    h->addStretch(1);

    connect(c_, &Controller::playStateChanged, this, &TransportBar::refresh);
    connect(c_, &Controller::playbackSettingsChanged, this, &TransportBar::refresh);
    connect(c_, &Controller::projectChanged, this, &TransportBar::refresh);
    connect(c_, &Controller::audioChanged, this, &TransportBar::refresh);
    connect(c_, &Controller::clipSelectionChanged, this, &TransportBar::refresh);
    connect(c_, &Controller::analysisStarted, this, &TransportBar::refresh);
    connect(c_, &Controller::analysisFinished, this, &TransportBar::refresh);
    connect(c_, &Controller::positionChanged, this, &TransportBar::updatePosition);
    spin_ = new QTimer(this);
    spin_->setInterval(70);
    connect(spin_, &QTimer::timeout, this, &TransportBar::updateLoading);
    connect(c_, &Controller::busyChanged, this, &TransportBar::updateLoading);
    refresh();
    updatePosition(0);
}

void TransportBar::refreshRecord() {
    const Recorder* r = c_->recorder();
    const QString state = r->state() == Recorder::State::CountIn     ? QStringLiteral("countin")
                          : r->state() == Recorder::State::Recording ? QStringLiteral("recording")
                                                                     : QString();
    if (record_->property("recording").toString() != state) {
        record_->setProperty("recording", state);
        record_->style()->unpolish(record_);
        record_->style()->polish(record_);
    }
    if (r->active())
        record_->setToolTip(tr("Recording into %1 - click, Space or Stop to keep the take, Esc to discard it")
                                .arg(r->targetText()));
    else
        record_->setToolTip(tr("Record from the playhead into %1 (Ctrl+Shift+N)\n"
                               "The arrow: input, boost, count-in and which lane")
                                .arg(r->targetText()));
}

void TransportBar::updateLoading() {
    const bool loading = c_->audioLoading() || c_->playPending();
    const QString base = c_->isPlaying() ? "pause" : "play";
    if (!loading) {
        spin_->stop();
        if (showingSpinner_) {
            showingSpinner_ = false;
            setIcon(play_, base);
            play_->setToolTip(tr("Play / Pause (Space)"));
        }
        return;
    }
    showingSpinner_ = true;
    if (motion::enabled()) {
        if (!spin_->isActive()) spin_->start();
        spinAngle_ = (spinAngle_ + 30) % 360;
    } else {
        spin_->stop();  // View > Animations off: a still ring
        spinAngle_ = 90;
    }
    play_->setIcon(loadingIcon(base, spinAngle_, c_->playPending()));
    const QString what = c_->busyText().isEmpty() ? tr("Loading audio…") : c_->busyText();
    play_->setToolTip(c_->playPending() ? tr("%1\nPlayback starts by itself when it is ready (Space again: do not start)").arg(what)
                                        : tr("%1\nPlay now plays what is ready; the rest joins when loaded").arg(what));
}

void TransportBar::addWindowButtons(QAction* leftPanel, QAction* rightPanel, const QList<QAction*>& playback,
                                    const QList<QWidget*>& trailing) {
    int at = layout_->indexOf(return_) + 1;
    for (QAction* a : playback) layout_->insertWidget(at++, actionButton(a));
    layout_->insertWidget(0, actionButton(leftPanel));
    layout_->insertWidget(1, vline());
    for (QWidget* w : trailing) {
        layout_->addWidget(w);
        if (auto* b = qobject_cast<QToolButton*>(w); b && b->toolButtonStyle() == Qt::ToolButtonTextBesideIcon) makeCompactable(b);
    }
    layout_->addWidget(vline());
    layout_->addWidget(actionButton(rightPanel));
}

void TransportBar::makeCompactable(QToolButton* b) {
    compactables_.append(b);
    // An explicit minimum lets the layout squeeze the button to its icon, so the window can
    // get narrower than the full row; updateCompact then drops the text.
    b->setMinimumWidth(b->iconSize().width() + 14);
    b->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
}

void TransportBar::resizeEvent(QResizeEvent* e) {
    QFrame::resizeEvent(e);
    updateCompact();
}

void TransportBar::updateCompact() {
    // The width the full row would need (measured from the compact one when compact).
    int full = layout_->sizeHint().width();
    if (compact_) {
        const QFontMetrics fm(font());
        for (QToolButton* b : compactables_) full += fm.horizontalAdvance(b->text()) + 8;
        full += time_->sizeHint().width() + layout_->spacing();
    }
    const bool want = full > width();
    if (want == compact_) return;
    compact_ = want;
    for (QToolButton* b : compactables_) b->setToolButtonStyle(want ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextBesideIcon);
    time_->setVisible(!want);
}

void TransportBar::refresh() {
    const bool playing = c_->isPlaying();
    refreshRecord();
    if (!showingSpinner_) setIcon(play_, playing ? "pause" : "play");
    updateLoading();
    {
        const QSignalBlocker b(loop_);
        loop_->setChecked(c_->loopEnabled());
        loop_->setEnabled(c_->loopRange().has_value());
    }
    {
        const QSignalBlocker b(metronome_);
        metronome_->setChecked(c_->metronome());
    }
    {
        const QSignalBlocker b(return_);
        return_->setChecked(c_->returnToStart());
    }
    for (int i = 0; i < 4; ++i) modes_[i]->setChecked(static_cast<int>(c_->mode()) == i);
    speed_->setCurrentIndex(speed_->findData(c_->speed()));
    if (speed_->currentIndex() < 0) speed_->setCurrentIndex(6);
    // A/B: the Original or Tab button lights up while that source is heard. Only colours
    // change (the theme style sheet), never a text or a width, so nothing in the bar moves.
    const bool ab = c_->mode() == PlaybackMode::AB;
    const QString heard = !ab ? QString() : c_->abHearingTab() ? QStringLiteral("tab") : QStringLiteral("original");
    for (int i = 0; i < 2; ++i) {
        const QString want = heard == (i == 0 ? QStringLiteral("original") : QStringLiteral("tab")) ? heard : QString();
        if (modes_[i]->property("hearing").toString() == want) continue;
        modes_[i]->setProperty("hearing", want);
        modes_[i]->style()->unpolish(modes_[i]);
        modes_[i]->style()->polish(modes_[i]);
    }
    modes_[3]->setToolTip(ab ? (c_->abHearingTab() ? tr("A/B: hearing the tab now (Ctrl+4)") : tr("A/B: hearing the recording now (Ctrl+4)"))
                             : tr("Alternate between recording and tab on every loop pass, or every 2 bars (Ctrl+4)"));
    const bool has = c_->hasAudio();
    split_->setEnabled(has);
    analyze_->setEnabled(has && !c_->analysisRunning());
    analyze_->setText(c_->selectionScopeText());
    updateCompact();
    analyze_->setToolTip(tr("%1 — select a clip or a lane (click its name at the left), or right-drag a loop range\n"
                            "to analyse only that. Nothing selected: the whole recording.")
                             .arg(c_->selectionScopeText()));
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
