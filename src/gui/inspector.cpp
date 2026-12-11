#include "gui/inspector.h"

#include <QComboBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QToolButton>
#include <cmath>

#include "core/pitch.h"
#include "guitar/fingering.h"
#include "gui/controller.h"
#include "gui/icons.h"
#include "gui/tab_editor.h"
#include "gui/theme.h"

namespace fl::ui {

namespace {
const std::pair<const char*, Tick> kDurations[] = {
    {"Whole", 4 * kPPQ},         {"Dotted half", 3 * kPPQ},    {"Half", 2 * kPPQ},
    {"Dotted quarter", kPPQ * 3 / 2}, {"Quarter", kPPQ},       {"Dotted eighth", kPPQ * 3 / 4},
    {"Eighth", kPPQ / 2},        {"Quarter triplet", kPPQ * 2 / 3}, {"Sixteenth", kPPQ / 4},
    {"Eighth triplet", kPPQ / 3}, {"32nd", kPPQ / 8},          {"Sixteenth triplet", kPPQ / 6}};

QString position(const Project& p, Tick t) {
    const TimeSignature ts = p.tempoMap.timeSignature();
    const Tick bar = t / ts.ticksPerBar();
    const Tick inBar = t % ts.ticksPerBar();
    const Tick beat = inBar / ts.ticksPerBeat();
    const Tick rest = inBar % ts.ticksPerBeat();
    return QString("%1.%2.%3").arg(bar + 1).arg(beat + 1).arg(rest, 3, 10, QChar('0'));
}

QLabel* muted(const QString& text = {}) {
    auto* l = new QLabel(text);
    l->setObjectName("muted");
    return l;
}

QFrame* divider() {
    auto* f = new QFrame;
    f->setObjectName("noteBarDivider");  // a thin vertical line (theme.cpp)
    f->setFixedSize(1, 16);
    return f;
}
}  // namespace

Inspector::Inspector(Controller* c, TabEditor* editor, QWidget* parent) : QWidget(parent), c_(c), ed_(editor) {
    setObjectName("noteBar");  // styled by the theme (theme.cpp)
    setAttribute(Qt::WA_StyledBackground);
    setFixedHeight(32);  // the same with and without a note: nothing above or below moves
    auto* outer = new QHBoxLayout(this);
    outer->setContentsMargins(10, 0, 10, 0);
    stack_ = new QStackedWidget;
    outer->addWidget(stack_);

    auto* empty = muted(tr("No note selected  ·  click a fret number  ·  digits set the fret  ·  A shows the other strings "
                           "it can be played on  ·  Ctrl+↑/↓ other string  ·  Shift+↑/↓ transpose  ·  +/− length  ·  L lock"));
    empty->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);  // clipped, never widens the window
    stack_->addWidget(empty);

    auto* page = new QWidget;
    auto* h = new QHBoxLayout(page);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(6);
    pitch_ = new QLabel;
    pitch_->setFont(uiFont(10.5, true));
    pitch_->setTextFormat(Qt::RichText);
    h->addWidget(pitch_);
    where_ = muted();
    h->addWidget(where_);
    h->addWidget(divider());

    h->addWidget(muted(tr("Fret")));
    fret_ = new QSpinBox;
    fret_->setRange(0, 24);
    fret_->setFixedWidth(62);
    connect(fret_, &QSpinBox::valueChanged, this, [this](int v) {
        const TabNote* n = c_->primaryTabNote();
        if (!n || n->position.fret == v) return;
        const std::string id = n->id;
        c_->edit(tr("Set fret %1").arg(v), [&](Project& p) { setFret(p, id, v); });
    });
    h->addWidget(fret_);
    positions_ = new QToolButton;
    positions_->setObjectName("positionsButton");
    positions_->setCheckable(true);
    positions_->setText(tr("Positions"));
    positions_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    setIcon(positions_, "fingering");
    positions_->setToolTip(tr("Show the other strings this note can be played on, right in the tab; click one to move "
                              "the note there (A, Esc hides them)"));
    connect(positions_, &QToolButton::toggled, ed_, &TabEditor::setShowPositions);
    connect(ed_, &TabEditor::positionsChanged, this, [this] {
        const QSignalBlocker b(positions_);
        positions_->setChecked(ed_->showPositions());
        const size_t n = ed_->positionChoices().size();
        positions_->setText(ed_->showPositions() && n ? tr("Positions · %1").arg(n) : tr("Positions"));
    });
    h->addWidget(positions_);
    h->addWidget(divider());

    h->addWidget(muted(tr("Length")));
    duration_ = new QComboBox;
    for (const auto& [name, ticks] : kDurations) duration_->addItem(tr(name), static_cast<qlonglong>(ticks));
    duration_->setFixedWidth(128);
    connect(duration_, &QComboBox::activated, this, [this] {
        const Tick t = duration_->currentData().toLongLong();
        const IdSet ids = c_->selection();
        c_->edit(tr("Set duration"), [&](Project& p) { setDurationTicks(p, ids, t); });
    });
    h->addWidget(duration_);
    h->addWidget(muted(tr("Vel")));
    velocity_ = new QSlider(Qt::Horizontal);
    velocity_->setRange(5, 100);
    velocity_->setFixedWidth(80);
    connect(velocity_, &QSlider::sliderReleased, this, [this] {
        const double v = velocity_->value() / 100.0;
        const IdSet ids = c_->selection();
        c_->edit(tr("Set velocity"), [&](Project& p) { setVelocity(p, ids, v); });
    });
    connect(velocity_, &QSlider::valueChanged, this, [this](int v) { velocity_->setToolTip(tr("Velocity %1 %").arg(v)); });
    h->addWidget(velocity_);
    h->addWidget(divider());

    confidence_ = new QLabel;
    confidence_->setTextFormat(Qt::RichText);
    h->addWidget(confidence_);
    playability_ = new QLabel;
    playability_->setTextFormat(Qt::RichText);
    playability_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);  // gives way first; the tooltip has it all
    playability_->setMinimumWidth(40);
    h->addWidget(playability_, 1);

    octave_ = new QToolButton;
    octave_->setToolTip(tr("The detector was unsure between octaves for this note."));
    connect(octave_, &QToolButton::clicked, this, [this] {
        const TabNote* n = c_->primaryTabNote();
        if (!n || octaveTarget_ < 0) return;
        const int semis = octaveTarget_ - n->pitch;
        const std::string id = n->id;
        c_->edit(tr("Use alternative octave"), [&](Project& p) { transpose(p, {id}, semis); });
    });
    {
        QSizePolicy sp = octave_->sizePolicy();
        sp.setRetainSizeWhenHidden(true);  // its room is kept, so nothing moves when it comes and goes
        octave_->setSizePolicy(sp);
    }
    h->addWidget(octave_);
    locked_ = new QToolButton;
    locked_->setCheckable(true);
    setIcon(locked_, "lock");
    locked_->setToolTip(tr("Lock string/fret: the fingering optimizer keeps it (L)"));
    connect(locked_, &QToolButton::toggled, this, [this](bool on) {
        const IdSet ids = c_->selection();
        c_->edit(on ? tr("Lock position") : tr("Unlock position"), [&](Project& p) { setLocked(p, ids, on); });
    });
    h->addWidget(locked_);
    h->addWidget(divider());
    timing_ = muted();
    h->addWidget(timing_);
    stack_->addWidget(page);

    connect(c_, &Controller::selectionChanged, this, &Inspector::refresh);
    connect(c_, &Controller::projectChanged, this, &Inspector::refresh);
    refresh();
}

void Inspector::setPositionsAvailable(bool on) {
    positionsAvailable_ = on;
    if (!on) ed_->setShowPositions(false);
    refresh();
}

void Inspector::refresh() {
    const TabNote* n = c_->primaryTabNote();
    if (!n) {
        stack_->setCurrentIndex(0);
        return;
    }
    stack_->setCurrentIndex(1);
    const Project& p = c_->project();
    const size_t count = c_->selection().size();
    const Palette& pal = colors();
    const QSignalBlocker b1(fret_), b2(duration_), b3(velocity_), b4(locked_);
    pitch_->setText(QString::fromStdString(noteName(n->pitch)) +
                    (count > 1 ? QString("<span style='font-size:8.5pt;font-weight:400;color:%2'> +%1</span>")
                                     .arg(count - 1)
                                     .arg(pal.textMuted.name())
                               : QString()));
    pitch_->setToolTip(count > 1 ? tr("%1 more notes selected: Length, Vel and the lock change them all").arg(count - 1) : QString());
    where_->setText(tr("string %1 (%2)%3")
                        .arg(n->position.string)
                        .arg(QString::fromStdString(pitchClassName(p.instrument.effectiveOpenPitch(n->position.string))))
                        .arg(p.instrument.capo ? tr(" · capo %1").arg(p.instrument.capo) : QString()));
    fret_->setRange(0, p.instrument.maxRelativeFret());
    fret_->setValue(n->position.fret);
    fret_->setEnabled(count == 1);
    positions_->setEnabled(count == 1 && positionsAvailable_);
    positions_->setToolTip(positionsAvailable_
                               ? tr("Show the other strings this note can be played on, right in the tab; click one to "
                                    "move the note there (A, Esc hides them)")
                               : tr("Positions are shown in the Timeline and Page views"));
    int di = -1;
    for (int i = 0; i < duration_->count(); ++i)
        if (duration_->itemData(i).toLongLong() == n->durationTicks) di = i;
    if (di < 0) {
        duration_->setCurrentIndex(-1);
        duration_->setPlaceholderText(tr("%1 ticks").arg(n->durationTicks));
    } else {
        duration_->setCurrentIndex(di);
    }
    velocity_->setValue(static_cast<int>(std::lround(n->velocity * 100)));
    const int conf = static_cast<int>(std::lround(n->confidence * 100));
    const QColor cc = n->confidence < 0.45 ? pal.lowConfidence : n->confidence < 0.7 ? pal.midConfidence : pal.success;
    confidence_->setText(QString("<span style='color:%1'>●</span> %2 %").arg(cc.name()).arg(conf));
    const QString src = n->source == NoteSource::Detected ? tr("Detected") : n->source == NoteSource::Edited ? tr("Detected, edited") : tr("Added by you");
    confidence_->setToolTip(tr("How sure the detector is: %1 % (%2)").arg(conf).arg(src));
    QString play;
    if (const NoteDifficulty* d = c_->difficulty(n->id); d && d->difficulty >= kHardNote) {
        play = QString("<span style='color:%1'>●</span> %2 (%3)")
                   .arg(pal.record.name(), tr(describe(d->issue)), QString::fromStdString(d->detail));
    } else if (d) {
        play = tr("A little awkward: %1").arg(QString::fromStdString(d->detail));
    } else {
        play = QString("<span style='color:%1'>%2</span>").arg(pal.textMuted.name(), tr("Comfortable"));
    }
    playability_->setText(play);
    playability_->setToolTip(play);
    locked_->setChecked(n->locked);
    timing_->setText(tr("bar %1").arg(position(p, n->startTick)));
    timing_->setToolTip(tr("Bar %1, %2 s on the grid; played at %3 s")
                            .arg(position(p, n->startTick))
                            .arg(p.tempoMap.ticksToSeconds(static_cast<double>(n->startTick)), 0, 'f', 3)
                            .arg(n->onsetS, 0, 'f', 3));

    octaveTarget_ = -1;
    for (const DetectedNote& d : p.detectedNotes)
        if (d.id == n->detectedId)
            for (int alt : d.alternativePitches)
                if (alt != n->pitch && alt >= p.instrument.lowestPitch() && alt <= p.instrument.highestPitch()) {
                    octaveTarget_ = alt;
                    break;
                }
    octave_->setVisible(octaveTarget_ >= 0 && count == 1);
    if (octaveTarget_ >= 0) octave_->setText(tr("Try %1").arg(QString::fromStdString(noteName(octaveTarget_))));
}

}  // namespace fl::ui
