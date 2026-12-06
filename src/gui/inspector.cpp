#include "gui/inspector.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <cmath>

#include "core/pitch.h"
#include "guitar/fingering.h"
#include "gui/controller.h"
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
}  // namespace

Inspector::Inspector(Controller* c, QWidget* parent) : QWidget(parent), c_(c) {
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(12, 8, 12, 12);
    stack_ = new QStackedWidget;
    outer->addWidget(stack_);
    // One fixed height for every state (no note, a note, with or without the octave button):
    // the panels below never jump when you click a note. Both pages keep their size in the
    // stack, so it is as tall as the note page.

    empty_ = new QLabel(tr("Select a note in the tab to see and edit its details.\n\n"
                           "Keys: digits set the fret · Ctrl+↑/↓ other string · Shift+↑/↓ transpose · "
                           "+/− duration · S split · J merge · L lock · Del delete"));
    empty_->setObjectName("muted");
    empty_->setWordWrap(true);
    empty_->setAlignment(Qt::AlignCenter);  // centred in the card's fixed height
    stack_->addWidget(empty_);

    auto* page = new QWidget;
    auto* v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(6);
    pitch_ = new QLabel;
    pitch_->setFont(uiFont(18, true));
    v->addWidget(pitch_);
    where_ = new QLabel;
    where_->setObjectName("muted");
    v->addWidget(where_);
    auto* f = new QFormLayout;
    f->setHorizontalSpacing(10);
    f->setVerticalSpacing(6);
    fret_ = new QSpinBox;
    fret_->setRange(0, 24);
    connect(fret_, &QSpinBox::valueChanged, this, [this](int v) {
        const TabNote* n = c_->primaryTabNote();
        if (!n || n->position.fret == v) return;
        const std::string id = n->id;
        c_->edit(tr("Set fret %1").arg(v), [&](Project& p) { setFret(p, id, v); });
    });
    f->addRow(tr("Fret"), fret_);
    duration_ = new QComboBox;
    for (const auto& [name, ticks] : kDurations) duration_->addItem(tr(name), static_cast<qlonglong>(ticks));
    connect(duration_, &QComboBox::activated, this, [this] {
        const Tick t = duration_->currentData().toLongLong();
        const IdSet ids = c_->selection();
        c_->edit(tr("Set duration"), [&](Project& p) { setDurationTicks(p, ids, t); });
    });
    f->addRow(tr("Duration"), duration_);
    velocity_ = new QSlider(Qt::Horizontal);
    velocity_->setRange(5, 100);
    connect(velocity_, &QSlider::sliderReleased, this, [this] {
        const double v = velocity_->value() / 100.0;
        const IdSet ids = c_->selection();
        c_->edit(tr("Set velocity"), [&](Project& p) { setVelocity(p, ids, v); });
    });
    f->addRow(tr("Velocity"), velocity_);
    timing_ = new QLabel;
    timing_->setObjectName("muted");
    timing_->setFixedHeight(2 * timing_->fontMetrics().lineSpacing() + 2);  // always two lines
    f->addRow(tr("Position"), timing_);
    confidence_ = new QLabel;
    f->addRow(tr("Confidence"), confidence_);
    source_ = new QLabel;
    source_->setObjectName("muted");
    f->addRow(tr("Source"), source_);
    playability_ = new QLabel;
    playability_->setWordWrap(true);
    playability_->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    playability_->setFixedHeight(2 * playability_->fontMetrics().lineSpacing() + 2);  // up to two lines
    f->addRow(tr("Playing"), playability_);
    v->addLayout(f);
    locked_ = new QCheckBox(tr("Lock string/fret"));
    locked_->setToolTip(tr("The fingering optimizer keeps this string and fret (L)"));
    connect(locked_, &QCheckBox::toggled, this, [this](bool on) {
        const IdSet ids = c_->selection();
        c_->edit(on ? tr("Lock position") : tr("Unlock position"), [&](Project& p) { setLocked(p, ids, on); });
    });
    v->addWidget(locked_);
    octave_ = new QPushButton;
    octave_->setToolTip(tr("The detector was unsure between octaves for this note."));
    connect(octave_, &QPushButton::clicked, this, [this] {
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
    v->addWidget(octave_);

    auto* altLabel = new QLabel(tr("ALTERNATIVE POSITIONS"));
    altLabel->setObjectName("section");
    v->addWidget(altLabel);
    alternatives_ = new QListWidget;
    alternatives_->setToolTip(tr("Same pitch on other strings. The cost is the extra playing difficulty for the whole "
                                 "passage. Double-click to use."));
    connect(alternatives_, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
        const TabNote* n = c_->primaryTabNote();
        if (!n) return;
        const FretPosition pos{item->data(Qt::UserRole).toInt(), item->data(Qt::UserRole + 1).toInt()};
        const std::string id = n->id;
        c_->edit(tr("Change position"), [&](Project& p) { setPosition(p, id, pos); });
    });
    alternatives_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    alternatives_->setWordWrap(true);
    {
        // Room for four positions; more scroll.
        const int row = alternatives_->fontMetrics().height() + 10;
        alternatives_->setFixedHeight(4 * row + 10);
    }
    v->addWidget(alternatives_);
    stack_->addWidget(page);

    connect(c_, &Controller::selectionChanged, this, &Inspector::refresh);
    connect(c_, &Controller::projectChanged, this, &Inspector::refresh);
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
    const QSignalBlocker b1(fret_), b2(duration_), b3(velocity_), b4(locked_);
    pitch_->setText(QString::fromStdString(noteName(n->pitch)) +
                    (count > 1 ? tr("  <span style='font-size:9pt;color:%2'>+%1 more selected</span>").arg(count - 1).arg(colors().textMuted.name())
                               : QString()));
    pitch_->setTextFormat(Qt::RichText);
    where_->setText(tr("String %1 (%2) · fret %3%4")
                        .arg(n->position.string)
                        .arg(QString::fromStdString(pitchClassName(p.instrument.effectiveOpenPitch(n->position.string))))
                        .arg(n->position.fret)
                        .arg(p.instrument.capo ? tr(" · capo %1").arg(p.instrument.capo) : QString()));
    fret_->setRange(0, p.instrument.maxRelativeFret());
    fret_->setValue(n->position.fret);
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
    timing_->setText(tr("bar %1 · %2 s\n(played at %3 s)")
                         .arg(position(p, n->startTick))
                         .arg(p.tempoMap.ticksToSeconds(static_cast<double>(n->startTick)), 0, 'f', 3)
                         .arg(n->onsetS, 0, 'f', 3));
    const int conf = static_cast<int>(std::lround(n->confidence * 100));
    const Palette& pal = colors();
    const QColor cc = n->confidence < 0.45 ? pal.lowConfidence : n->confidence < 0.7 ? pal.midConfidence : pal.success;
    confidence_->setText(QString("<span style='color:%1'>●</span> %2 %").arg(cc.name()).arg(conf));
    confidence_->setTextFormat(Qt::RichText);
    const QString src = n->source == NoteSource::Detected ? tr("Detected") : n->source == NoteSource::Edited ? tr("Detected, edited") : tr("Added by you");
    source_->setText(src);
    if (const NoteDifficulty* d = c_->difficulty(n->id); d && d->difficulty >= kHardNote) {
        playability_->setText(QString("<span style='color:%1'>●</span> %2 (%3)")
                                  .arg(pal.record.name(), tr(describe(d->issue)), QString::fromStdString(d->detail)));
    } else if (d) {
        playability_->setText(tr("A little awkward: %1").arg(QString::fromStdString(d->detail)));
    } else {
        playability_->setText(tr("Comfortable"));
    }
    playability_->setTextFormat(Qt::RichText);
    playability_->setToolTip(playability_->text());  // the whole text, should it need more than two lines
    locked_->setChecked(n->locked);

    octaveTarget_ = -1;
    for (const DetectedNote& d : p.detectedNotes)
        if (d.id == n->detectedId)
            for (int alt : d.alternativePitches)
                if (alt != n->pitch && alt >= p.instrument.lowestPitch() && alt <= p.instrument.highestPitch()) {
                    octaveTarget_ = alt;
                    break;
                }
    octave_->setVisible(octaveTarget_ >= 0 && count == 1);
    if (octaveTarget_ >= 0) octave_->setText(tr("Try %1 instead").arg(QString::fromStdString(noteName(octaveTarget_))));

    alternatives_->clear();
    if (count == 1) {
        const auto alts = alternativesForNote(p.notes, noteIndex(p, n->id), p.instrument,
                                              weightsFor(p.settings.fingering, p.settings.targetPosition));
        for (const auto& a : alts) {
            QString text = tr("String %1 · fret %2").arg(a.position.string).arg(a.position.fret);
            text += a.optimal ? tr("   — easiest") : QString("   +%1").arg(a.costDelta, 0, 'f', 2);
            if (a.position == n->position) text += tr("   (current)");
            auto* item = new QListWidgetItem(text);
            item->setData(Qt::UserRole, a.position.string);
            item->setData(Qt::UserRole + 1, a.position.fret);
            if (a.position == n->position) item->setForeground(pal.accent);
            alternatives_->addItem(item);
        }
    }
    alternatives_->setEnabled(count == 1);
}

}  // namespace fl::ui
