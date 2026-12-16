#include "gui/tab_view.h"

#include <QContextMenuEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <unordered_set>

#include "core/pitch.h"
#include "gui/controller.h"
#include "gui/recorder.h"
#include "gui/tab_editor.h"
#include "gui/theme.h"
#include "gui/timeline.h"
#include "gui/transcribing.h"
#include "gui/waveform_view.h"
#include "tab/quantize.h"

namespace fl::ui {

namespace {
constexpr int kRhythmH = 34;
}  // namespace

TabView::TabView(Controller* controller, TimelineModel* timeline, TabEditor* editor, QWidget* parent)
    : QWidget(parent), c_(controller), tl_(timeline), ed_(editor) {
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setAttribute(Qt::WA_OpaquePaintEvent);
    connect(tl_, &TimelineModel::changed, this, qOverload<>(&QWidget::update));
    connect(c_, &Controller::projectChanged, this, [this] {
        rebuildRhythm();
        update();
    });
    connect(c_, &Controller::selectionChanged, this, qOverload<>(&QWidget::update));
    connect(ed_, &TabEditor::positionsChanged, this, [this] {
        hoverPosition_ = -1;
        update();
    });
    connect(c_, &Controller::highlightChanged, this, qOverload<>(&QWidget::update));
    connect(c_, &Controller::playbackSettingsChanged, this, qOverload<>(&QWidget::update));
    // The live notes of a take being recorded: about ten repaints a second is enough.
    connect(c_->recorder(), &Recorder::liveUpdated, this, [this, n = 0]() mutable {
        if (!c_->recorder()->active() || ++n % 3 == 0) update();
    });
    followTranscribing(this, c_, tl_, [this] { return QRectF(tl_->leftMargin(), 0, width() - tl_->leftMargin(), height()); },
                       false);
    connect(c_->recorder(), &Recorder::stateChanged, this, qOverload<>(&QWidget::update));
    connect(c_, &Controller::positionChanged, this, [this](double s) {
        // Only what changed is repainted: the strip the playhead moved over and the notes that
        // started or stopped sounding. (A full repaint on every tick kept the GUI thread busy
        // during playback: 40-60 ms for a song in view.)
        const double x = tl_->xForTime(s);
        const Project& proj = c_->project();
        std::unordered_set<std::string> now;
        if (c_->isPlaying() || s > 0)
            for (const TabNote& n : proj.notes)
                if (fl::isVisible(proj, n) && s >= proj.tempoMap.ticksToSeconds(static_cast<double>(n.startTick)) &&
                    s < proj.tempoMap.ticksToSeconds(static_cast<double>(n.endTick())))
                    now.insert(n.id);
        QRegion dirty;
        if (std::abs(x - lastPlayheadX_) >= 1.0) {
            const double a = std::min(x, lastPlayheadX_ < 0 ? x : lastPlayheadX_);
            const double b = std::max(x, lastPlayheadX_);
            dirty += QRect(static_cast<int>(std::floor(a)) - 8, 0, static_cast<int>(std::ceil(b - a)) + 17, height());
        }
        auto addNote = [&](const std::string& id) {
            if (const TabNote* n = findNote(proj, id)) {
                const double xs = tickX(n->startTick), xe = tickX(n->endTick());
                const double y = stringY(n->position.string);
                dirty += QRectF(xs - 16, y - 11, xe - xs + 32, 22).toAlignedRect();
            }
        };
        for (const auto& id : now)
            if (!sounding_.count(id)) addNote(id);
        for (const auto& id : sounding_)
            if (!now.count(id)) addNote(id);
        sounding_ = std::move(now);
        if (!dirty.isEmpty()) update(dirty);
        // Only once the strip is repainted: at low zoom the playhead moves less than a pixel per
        // tick, and remembering every sub-pixel step kept it from ever being redrawn.
        if (std::abs(x - lastPlayheadX_) >= 1.0) lastPlayheadX_ = x;
    });
    connect(ed_, &TabEditor::caretChanged, this, qOverload<>(&QWidget::update));
    connect(ed_, &TabEditor::alikeChanged, this, qOverload<>(&QWidget::update));
    connect(ed_, &TabEditor::ensureVisible, this, [this](Tick t) {
        if (isVisible()) tl_->ensureVisible(c_->project().tempoMap.ticksToSeconds(static_cast<double>(t)), false);
    });
    rebuildRhythm();
}

void TabView::setPaper(bool paper) {
    paper_ = paper;
    update();
}

TabView::Colors TabView::viewColors() const {
    const Palette& pal = colors();
    if (paper_)
        return {QColor(255, 255, 255), QColor(244, 244, 241), QColor(150, 150, 150), QColor(60, 60, 60),
                QColor(20, 20, 20), QColor(95, 95, 95), QColor(150, 150, 150), QColor(210, 210, 205)};
    return {pal.surface, pal.panel, pal.staffLine, pal.barLine, pal.text, pal.textMuted, pal.textFaint, pal.border};
}

int TabView::lineGap() const {
    const int strings = std::max(2, c_->project().instrument.stringCount());
    const int avail = height() - staffTop() - kRhythmH - 46;
    return std::clamp(avail / (strings - 1), 18, 30);
}

int TabView::staffBottom() const { return static_cast<int>(stringY(c_->project().instrument.stringCount())); }

double TabView::tickX(Tick t) const {
    return tl_->xForTime(c_->project().tempoMap.ticksToSeconds(static_cast<double>(t)));
}

Tick TabView::tickAtX(double x, bool snap) const {
    const double ticks = c_->project().tempoMap.secondsToTicks(tl_->timeForX(x));
    if (!snap) return std::max<Tick>(0, static_cast<Tick>(ticks));
    const Tick g = gridTicks(c_->project().settings.grid);
    return std::max<Tick>(0, static_cast<Tick>(std::floor(ticks / static_cast<double>(g) + 0.5)) * g);
}

int TabView::stringAtY(double y) const {
    const int s = static_cast<int>(std::lround((y - staffTop()) / lineGap())) + 1;
    return std::clamp(s, 1, c_->project().instrument.stringCount());
}

QRectF TabView::noteRect(const TabNote& n) const {
    const double x = tickX(n.startTick);
    double w = n.position.fret >= 10 ? 18 : 12;
    if (n.technique == Technique::Harmonic) w += 10;
    return QRectF(x - w / 2, stringY(n.position.string) - 8, w, 16);
}

std::vector<TabView::PositionBox> TabView::positionBoxes() const {
    std::vector<PositionBox> out;
    const TabNote* n = ed_->positionChoices().empty() ? nullptr : findNote(c_->project(), ed_->positionsNote());
    if (!n) return out;
    const double x = tickX(n->startTick);
    for (const TabEditor::PositionChoice& ch : ed_->positionChoices()) {
        const double w = ch.position.fret >= 10 ? 21 : 16;
        out.push_back({QRectF(x - w / 2, stringY(ch.position.string) - 8.5, w, 17), ch});
    }
    return out;
}

int TabView::positionAt(QPointF pos) const {
    const auto boxes = positionBoxes();
    for (size_t i = 0; i < boxes.size(); ++i)
        if (boxes[i].rect.adjusted(-3, -2, 3, 2).contains(pos)) return static_cast<int>(i);
    return -1;
}

void TabView::paintPositions(QPainter& p, const Colors& col) {
    const auto boxes = positionBoxes();
    if (boxes.empty()) return;
    const Palette& pal = colors();
    const TabNote* n = findNote(c_->project(), ed_->positionsNote());
    const QRectF cur = noteRect(*n);
    // A faint guide down the note's column, through the places it can go.
    double y0 = cur.center().y(), y1 = y0;
    for (const PositionBox& b : boxes) {
        y0 = std::min(y0, b.rect.center().y());
        y1 = std::max(y1, b.rect.center().y());
    }
    QColor guide = pal.accent;
    guide.setAlpha(80);
    p.setPen(QPen(guide, 1.0, Qt::DashLine));
    p.drawLine(QPointF(cur.center().x(), y0), QPointF(cur.center().x(), y1));
    for (size_t i = 0; i < boxes.size(); ++i) {
        const PositionBox& b = boxes[i];
        const bool hover = static_cast<int>(i) == hoverPosition_;
        p.setPen(Qt::NoPen);
        p.setBrush(col.bg);  // hide the string line under it
        p.drawRoundedRect(b.rect, 4, 4);
        QColor fill = pal.accent;
        fill.setAlpha(hover ? 120 : 36);
        p.setBrush(fill);
        p.setPen(QPen(pal.accent, hover ? 1.6 : 1.1, b.choice.easiest || hover ? Qt::SolidLine : Qt::DashLine));
        p.drawRoundedRect(b.rect, 4, 4);
        p.setFont(tabFont(9.5));
        p.setPen(hover ? (paper_ ? QColor(20, 20, 20) : pal.text) : pal.accent);
        p.drawText(b.rect, Qt::AlignCenter, QString::number(b.choice.position.fret));
        // The easiest one is named; how much harder the others are is in their tooltip.
        if (b.choice.easiest) {
            p.setFont(uiFont(7, true));
            p.setPen(pal.accent);
            p.drawText(QRectF(b.rect.right() + 4, b.rect.top(), 60, b.rect.height()), Qt::AlignLeft | Qt::AlignVCenter, tr("easiest"));
        }
    }
}

const TabNote* TabView::noteAt(QPointF pos) const {
    const TabNote* best = nullptr;
    double bestD = 1e9;
    for (const TabNote& n : c_->project().notes) {
        if (!fl::isVisible(c_->project(), n)) continue;
        const QRectF r = noteRect(n).adjusted(-3, -2, 3, 2);
        if (!r.contains(pos)) continue;
        const double d = std::abs(r.center().x() - pos.x()) + std::abs(r.center().y() - pos.y());
        if (d < bestD) {
            bestD = d;
            best = &n;
        }
    }
    return best;
}

const TabNote* TabView::techniqueNoteAt(QPointF pos) const {
    // The same geometry as paintTechniques: from the previous visible note on the string to
    // the note, a slide line at the string, a slur arc above it.
    for (size_t i = 0; i < sortedNotes_.size(); ++i) {
        const TabNote& n = sortedNotes_[i];
        if (!isLegato(n.technique)) continue;
        const QRectF r = noteRect(n);
        const TabNote* prev = nullptr;
        for (size_t k = i; k-- > 0;)
            if (sortedNotes_[k].position.string == n.position.string && sortedNotes_[k].startTick < n.startTick) {
                prev = &sortedNotes_[k];
                break;
            }
        const double x0 = prev ? noteRect(*prev).right() + 1 : r.left() - 24, x1 = r.left() - 1;
        if (pos.x() < x0 - 2 || pos.x() > x1 + 2) continue;
        const double y = stringY(n.position.string);
        const bool hit = n.technique == Technique::Slide ? std::abs(pos.y() - y) <= 6 : pos.y() >= y - 27 && pos.y() <= y - 4;
        if (hit) return findNote(c_->project(), n.id);
    }
    return nullptr;
}

bool TabView::playheadHit(QPointF pos) const {
    // The playhead handle above the staff (and the line itself outside notes) can be dragged.
    const double px = tl_->xForTime(c_->positionS());
    return std::abs(pos.x() - px) <= 5 && (pos.y() < staffTop() - 12 || !noteAt(pos));
}

void TabView::rebuildRhythm() {
    sortedNotes_ = visibleNotes(c_->project());
    sortNotes(sortedNotes_);
    measures_ = buildMeasures(sortedNotes_, c_->project().tempoMap.timeSignature());
}

void TabView::resizeEvent(QResizeEvent*) { tl_->setViewWidth(width()); }

// ------------------------------------------------------------------ painting

void TabView::paintEvent(QPaintEvent* ev) {
    const Palette& pal = colors();
    const Colors col = viewColors();
    const Project& proj = c_->project();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), col.bg);
    const int left = static_cast<int>(tl_->leftMargin());
    const int strings = proj.instrument.stringCount();
    const int top = staffTop(), bottom = staffBottom();

    if (const auto& loop = c_->loopRange()) {
        QColor fill = pal.info;
        fill.setAlpha(c_->loopEnabled() ? 26 : 12);
        const double x0 = tl_->xForTime(loop->first), x1 = tl_->xForTime(loop->second);
        p.fillRect(QRectF(x0, 0, x1 - x0, height()), fill);
    }
    if (!paper_) paintBeatGrid(p, *tl_, *c_, QRect(left, top - 6, width() - left, bottom - top + 12), false);

    for (int s = 1; s <= strings; ++s) {
        p.setPen(QPen(col.staff, 1));
        p.drawLine(QPointF(left, stringY(s)), QPointF(width(), stringY(s)));
    }
    const TimeSignature ts = proj.tempoMap.timeSignature();
    const Tick barTicks = ts.ticksPerBar();
    const double t0 = tl_->timeForX(left), t1 = tl_->timeForX(width());
    p.setFont(uiFont(7.5));
    for (Tick b = std::max<Tick>(0, static_cast<Tick>(std::floor(proj.tempoMap.secondsToTicks(std::max(0.0, t0)) / barTicks)) * barTicks);;
         b += barTicks) {
        const double s = proj.tempoMap.ticksToSeconds(static_cast<double>(b));
        if (s > t1) break;
        const double x = tl_->xForTime(s);
        if (x < left) continue;
        p.setPen(QPen(col.bar, 1.2));
        p.drawLine(QPointF(x, top), QPointF(x, bottom));
        p.setPen(col.muted);
        p.drawText(QPointF(x + 3, top - 22), QString::number(b / barTicks + 1));
    }

    paintRhythm(p, col);

    const double play = c_->positionS();
    const bool playing = c_->isPlaying();
    p.setFont(tabFont(9.5));
    const auto& sel = c_->selection();
    const Tick moveDelta = drag_ == Drag::Move ? moveDelta_ : 0;
    for (const TabNote& n : proj.notes) {
        if (!fl::isVisible(proj, n)) continue;
        const bool selected = sel.count(n.id) > 0;
        const Tick start = n.startTick + (selected ? moveDelta : 0);
        const double xs = tickX(start), xe = tickX(start + n.durationTicks);
        const QRect er = ev->rect();
        if (xe < std::max<double>(left, er.left()) - 20 || xs > std::min<double>(width(), er.right()) + 20) continue;
        const double y = stringY(n.position.string);
        const double ns = proj.tempoMap.ticksToSeconds(static_cast<double>(n.startTick));
        const double ne = proj.tempoMap.ticksToSeconds(static_cast<double>(n.endTick()));
        const bool sounding = (playing || play > 0) && play >= ns && play < ne;
        QColor sustain = selected ? pal.accent : col.muted;
        sustain.setAlpha(sounding ? 150 : 60);
        p.setPen(Qt::NoPen);
        p.setBrush(sustain);
        p.fillRect(QRectF(xs, y - 2, std::max(2.0, xe - xs - 2), 4), sustain);  // a plain fill: cheap with many notes

        QString label = QString::number(n.position.fret);
        if (n.technique == Technique::Harmonic) label = "<" + label + ">";
        const QRectF r = noteRect(n).translated(xs - tickX(n.startTick), 0);
        // Detected notes are coloured by confidence; notes you entered or edited are blue.
        QColor fg = col.text;
        if (n.source == NoteSource::Added || n.source == NoteSource::Edited) fg = paper_ ? QColor(30, 90, 170) : pal.edited;
        else fg = n.confidence >= 0.85 ? col.text : confidenceColor(n.confidence);
        if (n.source == NoteSource::Detected) fg = laneTint(fg, n.sourceLane, 0.55);  // the shade of its lane
        if (paper_ && n.source == NoteSource::Detected && n.confidence < 0.85) fg = fg.darker(135);
        if (n.muted) fg = paper_ ? QColor(180, 180, 180) : pal.textFaint;  // muted: grey, not played
        QColor bg = col.bg;
        if (selected) {
            bg = pal.accent;
            fg = pal.onAccent;
        } else if (sounding) {
            bg = paper_ ? QColor(255, 226, 170) : pal.playingBg;
        } else if (ed_->alikeHighlight().count(n.id)) {
            // Highlight Alike: the same notes elsewhere, on a soft accent
            const QColor a = pal.accent;
            bg = QColor::fromRgbF(bg.redF() * 0.7 + a.redF() * 0.3, bg.greenF() * 0.7 + a.greenF() * 0.3, bg.blueF() * 0.7 + a.blueF() * 0.3);
        }
        p.setBrush(bg);
        p.setPen(sounding && !selected ? QPen(pal.accent, 1.2) : Qt::NoPen);
        p.drawRoundedRect(r, 3, 3);
        p.setPen(fg);
        p.drawText(r, Qt::AlignCenter, label);
        if (n.locked) {
            p.setPen(Qt::NoPen);
            p.setBrush(selected ? fg : pal.info);
            p.drawEllipse(QPointF(r.right() + 1, r.top() + 1), 2.2, 2.2);
        }
        if (c_->highlightHard() && c_->isHard(n.id)) {
            // Hard to play as written: a red outline and a small warning bar under the number.
            QColor warn = pal.record;
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(warn, 1.4));
            p.drawRoundedRect(r.adjusted(-1.5, -1.5, 1.5, 1.5), 4, 4);
            warn.setAlpha(200);
            p.setPen(QPen(warn, 2.0, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(r.left() + 2, r.bottom() + 3.5), QPointF(r.right() - 2, r.bottom() + 3.5));
        }
    }
    paintTechniques(p, col);
    paintPositions(p, col);

    // While recording: the notes heard so far, in red outlines (they become real notes when
    // the take is analysed). After the take they stay, faded and dashed, until its
    // transcription is done.
    const Recorder* rec = c_->recorder();
    if (rec->active() || !rec->pendingNotes().empty()) {
        const QRect er = ev->rect();
        const bool pending = !rec->active();
        p.save();
        if (pending) p.setOpacity(0.55);
        for (const LiveNote& n : pending ? rec->pendingNotes() : rec->liveNotes()) {
            const double xs = tl_->xForTime(n.onsetS), xe = tl_->xForTime(n.offsetS);
            if (xe < std::max<double>(left, er.left()) - 20 || xs > std::min<double>(width(), er.right()) + 20) continue;
            if (n.position.string < 1 || n.position.string > strings) continue;
            const double y = stringY(n.position.string);
            QColor sustain = pal.record;
            sustain.setAlpha(70);
            p.fillRect(QRectF(xs, y - 2, std::max(2.0, xe - xs - 2), 4), sustain);
            const QString label = QString::number(n.position.fret);
            const double w = std::max(14.0, p.fontMetrics().horizontalAdvance(label) + 6.0);
            const QRectF r(xs - w / 2, y - 8, w, 16);
            p.setBrush(col.bg);
            p.setPen(QPen(pal.record, 1.2, pending ? Qt::DashLine : Qt::SolidLine));
            p.drawRoundedRect(r, 3, 3);
            p.setPen(pal.record);
            p.drawText(r, Qt::AlignCenter, label);
        }
        p.restore();
    }

    if (hasFocus() && sel.empty()) {
        const double x = tickX(ed_->caretTick());
        const double y = stringY(ed_->caretString());
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(pal.accent, 1.4, Qt::DashLine));
        p.drawRoundedRect(QRectF(x - 7, y - 9, 14, 18), 3, 3);
        if (!ed_->digitBuffer().isEmpty()) {
            p.setPen(pal.accent);
            p.drawText(QRectF(x - 9, y - 9, 18, 18), Qt::AlignCenter, ed_->digitBuffer());
        }
    }
    if (drag_ == Drag::Rubber) {
        QColor fill = pal.accent;
        fill.setAlpha(30);
        p.setBrush(fill);
        p.setPen(QPen(pal.accent, 1));
        p.drawRect(rubber_);
    }
    paintTranscribingIn(p, *c_, *tl_, QRectF(left, 0, width() - left, height()), false);

    // Left gutter: tuning names + TAB clef
    p.fillRect(QRect(0, 0, left, height()), col.gutter);
    p.setPen(col.border);
    p.drawLine(left - 1, 0, left - 1, height());
    p.setFont(uiFont(8, true));
    for (int s = 1; s <= strings; ++s) {
        p.setPen(s == ed_->caretString() && hasFocus() && sel.empty() ? pal.accent : col.muted);
        p.drawText(QRectF(0, stringY(s) - 8, left - 8, 16), Qt::AlignRight | Qt::AlignVCenter,
                   QString::fromStdString(pitchClassName(proj.instrument.effectiveOpenPitch(s))));
    }
    p.setPen(col.faint);
    p.setFont(uiFont(7, true));
    p.drawText(QRectF(0, bottom + 6, left, 14), Qt::AlignCenter, "TAB");
    if (proj.instrument.capo > 0) {
        p.setPen(pal.accent);
        p.drawText(QRectF(0, 4, left, 14), Qt::AlignCenter, QString("CAPO %1").arg(proj.instrument.capo));
    }

    // Playhead with a drag handle
    const double px = tl_->xForTime(play);
    if (px >= left) {
        p.setPen(QPen(pal.accent, drag_ == Drag::Playhead ? 2.0 : 1.5));
        p.drawLine(QPointF(px, 0), QPointF(px, height()));
        p.setPen(Qt::NoPen);
        p.setBrush(pal.accent);
        p.drawPolygon(QPolygonF({{px - 6, 0}, {px + 6, 0}, {px + 6, 6}, {px, 12}, {px - 6, 6}}));
    }
    // Remembered only when this paint drew the whole playhead (not a note-sized partial repaint).
    if (const QRect col(static_cast<int>(px) - 1, 0, 3, height()); ev->region().intersected(col) == QRegion(col))
        lastPlayheadX_ = px;

    if (proj.notes.empty()) {
        p.setPen(col.faint);
        p.setFont(uiFont(9.5));
        const QString msg = c_->hasAudio()
                                ? tr("Press Analyze (Ctrl+R) to transcribe the recording - or click a string and type fret numbers.")
                                : tr("Import a recording to transcribe it, click a string and type fret numbers, or draw notes in the Piano Roll (F7).");
        p.drawText(QRect(left, bottom + kRhythmH + 10, width() - left, 40), Qt::AlignCenter, msg);
    }
    if (hasFocus()) {
        p.setPen(QPen(pal.accent.darker(170), 1));
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(0.5, 0.5, width() - 1, height() - 1));
    }
}

void TabView::paintTechniques(QPainter& p, const Colors& col) {
    const Project& proj = c_->project();
    const int left = static_cast<int>(tl_->leftMargin());
    p.setFont(uiFont(6.5, true));
    for (size_t i = 0; i < sortedNotes_.size(); ++i) {
        const TabNote& n = sortedNotes_[i];
        const double x = tickX(n.startTick);
        if (x < left - 40 || x > width() + 40) continue;
        const double y = stringY(n.position.string);
        const QRectF r = noteRect(n);
        if (isLegato(n.technique)) {
            const TabNote* prev = nullptr;
            for (size_t k = i; k-- > 0;)
                if (sortedNotes_[k].position.string == n.position.string && sortedNotes_[k].startTick < n.startTick) {
                    prev = &sortedNotes_[k];
                    break;
                }
            const double x0 = prev ? noteRect(*prev).right() + 1 : r.left() - 24;
            const double x1 = r.left() - 1;
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(col.text, 1.2));
            if (n.technique == Technique::Slide) {
                const bool up = !prev || n.pitch > prev->pitch;
                p.drawLine(QPointF(x0, y + (up ? 3 : -3)), QPointF(x1, y + (up ? -3 : 3)));
            } else {
                QPainterPath arc;
                arc.moveTo(x0, y - 8);
                arc.quadTo((x0 + x1) / 2, y - 16, x1, y - 8);
                p.drawPath(arc);
                p.setPen(col.muted);
                p.drawText(QRectF((x0 + x1) / 2 - 8, y - 26, 16, 10), Qt::AlignCenter,
                           n.technique == Technique::HammerOn ? "H" : "P");
            }
        } else if (n.technique == Technique::Bend) {
            p.setPen(QPen(col.text, 1.2));
            QPainterPath curve;
            curve.moveTo(r.right() + 1, y);
            curve.quadTo(r.right() + 9, y, r.right() + 9, staffTop() - 10);
            p.setBrush(Qt::NoBrush);
            p.drawPath(curve);
            p.setBrush(col.text);
            p.drawPolygon(QPolygonF({{r.right() + 6, staffTop() - 8.0}, {r.right() + 9, staffTop() - 14.0},
                                     {r.right() + 12, staffTop() - 8.0}}));
            p.setPen(col.muted);
            p.drawText(QRectF(r.right() - 2, staffTop() - 26, 22, 10), Qt::AlignCenter,
                       n.bendSemitones >= 2 ? "full" : QString::fromUtf8("½"));
        }
        if (n.letRing) {
            const double xe = tickX(n.endTick());
            p.setPen(col.muted);
            p.drawText(QPointF(x - 4, staffTop() - 12), "let ring");
            p.setPen(QPen(col.muted, 1, Qt::DashLine));
            p.drawLine(QPointF(x + 34, staffTop() - 15), QPointF(std::max(x + 40, xe), staffTop() - 15));
        }
    }
    (void)proj;
}

void TabView::paintRhythm(QPainter& p, const Colors& col) {
    const int left = static_cast<int>(tl_->leftMargin());
    const double stemTop = staffBottom() + 10;
    const double stemBottom = stemTop + kRhythmH - 10;
    const QColor ink = col.muted;
    p.setRenderHint(QPainter::Antialiasing, false);
    for (const Measure& m : measures_) {
        const double mx0 = tickX(m.start), mx1 = tickX(m.end);
        if (mx1 < left || mx0 > width()) continue;
        std::vector<double> xs(m.events.size());
        for (size_t i = 0; i < m.events.size(); ++i) xs[i] = tickX(m.events[i].start);
        for (size_t i = 0; i < m.events.size(); ++i) {
            const RhythmEvent& e = m.events[i];
            const double x = xs[i];
            if (x < left - 4) continue;
            if (e.rest) {
                p.setPen(QPen(col.faint, 1));
                const double y = stemTop + 8;
                if (e.value.base <= 2) p.fillRect(QRectF(x - 4, y - (e.value.base == 1 ? 3 : 0), 8, 3), col.faint);
                else if (e.value.base == 4) {
                    p.drawLine(QPointF(x - 2, y - 6), QPointF(x + 2, y - 1));
                    p.drawLine(QPointF(x + 2, y - 1), QPointF(x - 2, y + 3));
                    p.drawLine(QPointF(x - 2, y + 3), QPointF(x + 2, y + 8));
                } else {
                    const int flags = e.value.base == 8 ? 1 : e.value.base == 16 ? 2 : 3;
                    p.drawLine(QPointF(x + 2, y - 4), QPointF(x - 1, y + 8));
                    for (int f = 0; f < flags; ++f) p.drawLine(QPointF(x - 3, y - 4 + f * 3), QPointF(x + 2, y - 4 + f * 3));
                }
                continue;
            }
            p.setPen(QPen(ink, 1));
            if (e.value.base >= 2) p.drawLine(QPointF(x, stemTop), QPointF(x, e.value.base == 2 ? stemTop + 10 : stemBottom));
            if (e.value.dotted) {
                p.setBrush(ink);
                p.drawEllipse(QPointF(x + 4, stemBottom - 3), 1.3, 1.3);
            }
            const bool beamed = e.beamGroup >= 0 &&
                                ((i > 0 && m.events[i - 1].beamGroup == e.beamGroup) ||
                                 (i + 1 < m.events.size() && m.events[i + 1].beamGroup == e.beamGroup));
            if (e.value.base >= 8 && !beamed) {
                const int flags = e.value.base == 8 ? 1 : e.value.base == 16 ? 2 : 3;
                for (int f = 0; f < flags; ++f)
                    p.drawLine(QPointF(x, stemBottom - f * 4), QPointF(x + 6, stemBottom - f * 4 - 6));
            }
            if (e.value.triplet && !beamed) {
                p.setFont(uiFont(6.5));
                p.drawText(QPointF(x - 3, stemBottom + 10), "3");
            }
        }
        for (size_t i = 0; i < m.events.size(); ++i) {
            const RhythmEvent& e = m.events[i];
            if (e.beamGroup < 0 || e.rest) continue;
            size_t j = i;
            while (j + 1 < m.events.size() && m.events[j + 1].beamGroup == e.beamGroup) ++j;
            if (j == i) continue;
            p.fillRect(QRectF(xs[i], stemBottom - 2, xs[j] - xs[i] + 1, 2.5), ink);
            for (size_t q = i; q <= j; ++q) {
                if (m.events[q].value.base < 16) continue;
                const bool next = q < j && m.events[q + 1].value.base >= 16;
                const bool prev = q > i && m.events[q - 1].value.base >= 16;
                if (next) p.fillRect(QRectF(xs[q], stemBottom - 6, xs[q + 1] - xs[q] + 1, 2.5), ink);
                else if (!prev) p.fillRect(QRectF(q < j ? xs[q] : xs[q] - 6, stemBottom - 6, 6, 2.5), ink);
            }
            if (e.value.triplet) {
                p.setFont(uiFont(6.5));
                p.setPen(ink);
                p.drawText(QPointF((xs[i] + xs[j]) / 2 - 3, stemBottom + 10), "3");
            }
            i = j;
        }
    }
    p.setRenderHint(QPainter::Antialiasing, true);
}

// ------------------------------------------------------------------ mouse

void TabView::mousePressEvent(QMouseEvent* e) {
    setFocus();
    pressPos_ = e->position();
    if (e->button() == Qt::MiddleButton) {  // pan in time
        drag_ = Drag::Pan;
        panScrollS_ = tl_->scrollS();
        setCursor(Qt::ClosedHandCursor);
        return;
    }
    if (e->button() != Qt::LeftButton) return;
    if (pressPos_.x() < tl_->leftMargin()) return;
    const bool ctrl = e->modifiers() & Qt::ControlModifier, shift = e->modifiers() & Qt::ShiftModifier;
    toggleNote_.clear();
    rubberBase_ = (ctrl || shift) ? c_->selection() : IdSet{};
    if (const int i = positionAt(pressPos_); i >= 0) {  // a shown position: the note moves there
        ed_->choosePosition(positionBoxes()[static_cast<size_t>(i)].choice.position);
        return;
    }
    if (playheadHit(pressPos_)) {
        drag_ = Drag::Playhead;
        update();
        return;
    }
    const TabNote* n = noteAt(pressPos_);
    if (!n && !ctrl) {
        if (const TabNote* t = techniqueNoteAt(pressPos_)) {
            // A click on a slide or slur selects the note it leads to: its key removes it.
            ed_->selectNote(t->id, shift, false);
            emit hint(t->technique == Technique::Slide ? tr("Slide selected - press / (or the Slide button) to remove it")
                                                       : tr("Slur selected - press H (or its button) to remove it"));
            update();
            return;
        }
    }
    if (n && !ctrl) {
        pressedNote_ = n->id;
        pressedOnSelected_ = c_->selection().count(n->id) > 0;
        if (!pressedOnSelected_) ed_->selectNote(n->id, shift, false);
        drag_ = Drag::Move;
        moveDelta_ = 0;
    } else {
        // Empty staff, or Ctrl on a note: a rectangle selects (Ctrl/Shift add to the
        // selection, as in FL Studio); a Ctrl+click without dragging toggles the note.
        pressedNote_.clear();
        if (n) {
            toggleNote_ = n->id;
        } else {
            if (!ctrl && !shift) c_->clearSelection();
            ed_->setCaret(tickAtX(pressPos_.x(), true), stringAtY(pressPos_.y()));
            emit hint(tr("Type a fret number to add a note on string %1 - double-click adds a note")
                          .arg(ed_->caretString()));
        }
        drag_ = Drag::Rubber;
        rubber_ = QRectF(pressPos_, pressPos_);
    }
    update();
}

void TabView::mouseMoveEvent(QMouseEvent* e) {
    if (drag_ == Drag::None) {
        if (const int i = positionAt(e->position()); i >= 0 || hoverPosition_ >= 0) {
            if (i != hoverPosition_) {
                hoverPosition_ = i;
                update();
            }
            if (i >= 0) {
                const TabEditor::PositionChoice ch = positionBoxes()[static_cast<size_t>(i)].choice;
                setCursor(Qt::PointingHandCursor);
                setToolTip(tr("String %1, fret %2 - %3. Click to move the note here.")
                               .arg(ch.position.string)
                               .arg(ch.position.fret)
                               .arg(ch.easiest ? tr("the easiest for this passage")
                                               : tr("a little harder for this passage (+%1)").arg(ch.cost, 0, 'f', 1)));
                return;
            }
        }
        const TabNote* n = noteAt(e->position());
        const TabNote* mark = n ? nullptr : techniqueNoteAt(e->position());
        setCursor(n || mark ? Qt::PointingHandCursor : playheadHit(e->position()) ? Qt::SizeHorCursor : Qt::ArrowCursor);
        if (mark) {
            setToolTip(mark->technique == Technique::Slide ? tr("Slide - click to select, then / removes it")
                                                           : tr("Slur - click to select, then H removes it"));
        } else if (n) {
            QString tech = n->technique != Technique::None ? QString(" - %1").arg(toString(n->technique)) : QString();
            setToolTip(QString("%1 - string %2 fret %3 - confidence %4 %%5%6")
                           .arg(QString::fromStdString(noteName(n->pitch)))
                           .arg(n->position.string)
                           .arg(n->position.fret)
                           .arg(std::lround(n->confidence * 100))
                           .arg(tech)
                           .arg(n->locked ? tr(" - locked") : QString()) +
                       c_->difficultyText(n->id));
        } else {
            setToolTip({});
        }
        return;
    }
    if (drag_ == Drag::Pan) {
        tl_->setScroll(panScrollS_ - (e->position().x() - pressPos_.x()) / tl_->pixelsPerSecond());
        return;
    }
    if (drag_ == Drag::Playhead) {
        // The playhead snaps to the grid (Alt: free).
        const Tick at = tickAtX(e->position().x(), !(e->modifiers() & Qt::AltModifier));
        c_->seek(std::clamp(c_->project().tempoMap.ticksToSeconds(static_cast<double>(at)), 0.0, c_->durationS()));
        return;
    }
    if (drag_ == Drag::Rubber) {
        rubber_ = QRectF(pressPos_, e->position()).normalized();
        if (rubber_.width() > 3 || rubber_.height() > 3) {
            IdSet ids = rubberBase_;
            for (const TabNote& n : c_->project().notes)
                if (fl::isVisible(c_->project(), n) && rubber_.intersects(noteRect(n))) ids.insert(n.id);
            c_->select(ids, ids.empty() ? std::string() : *ids.begin());
        }
        update();
    } else if (drag_ == Drag::Move) {
        const double dx = e->position().x() - pressPos_.x();
        if (std::abs(dx) < 5 && moveDelta_ == 0) return;
        const Tick a = tickAtX(pressPos_.x(), false), b = tickAtX(e->position().x(), false);
        const Tick g = gridTicks(c_->project().settings.grid);
        moveDelta_ = static_cast<Tick>(std::llround(static_cast<double>(b - a) / static_cast<double>(g))) * g;
        update();
    }
}

void TabView::mouseReleaseEvent(QMouseEvent* e) {
    if (e->button() == Qt::MiddleButton && drag_ == Drag::Pan) {
        drag_ = Drag::None;
        setCursor(Qt::ArrowCursor);
        return;
    }
    if (e->button() != Qt::LeftButton) return;
    if (drag_ == Drag::Move) {
        if (moveDelta_ != 0) {
            const Tick d = moveDelta_;
            ed_->editSelection(tr("Move notes"), [d](Project& p, const IdSet& ids) { moveNotes(p, ids, d); });
        } else if (pressedOnSelected_ && !(e->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier)) &&
                   !pressedNote_.empty()) {
            ed_->selectNote(pressedNote_, false, false);
        }
    } else if (drag_ == Drag::Rubber && rubber_.width() <= 3 && rubber_.height() <= 3) {
        if (!toggleNote_.empty()) {
            ed_->selectNote(toggleNote_, false, true);  // Ctrl+click toggles the note
        } else if (!c_->isPlaying()) {
            // A plain click on empty staff moves the playhead there (scrubbing).
            const Tick at = tickAtX(pressPos_.x(), !(e->modifiers() & Qt::AltModifier));  // on the grid; Alt: free
            c_->seek(std::max(0.0, c_->project().tempoMap.ticksToSeconds(static_cast<double>(at))));
        }
    }
    drag_ = Drag::None;
    toggleNote_.clear();
    moveDelta_ = 0;
    update();
}

void TabView::mouseDoubleClickEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton || e->position().x() < tl_->leftMargin()) return;
    if (noteAt(e->position())) return;
    ed_->addNoteAt(tickAtX(e->position().x(), true), stringAtY(e->position().y()));
    drag_ = Drag::None;
}

void TabView::wheelEvent(QWheelEvent* e) {
    if (ed_->velocityWheel(noteAt(e->position()), e)) {
        endAltWheel(this, e);
        e->accept();
        return;
    }
    const double t = tl_->timeForX(e->position().x());
    const double delta = e->angleDelta().y() != 0 ? e->angleDelta().y() : e->angleDelta().x();
    if (e->modifiers() & Qt::ControlModifier) tl_->zoom(std::pow(1.0015, delta), t);
    else tl_->setScroll(tl_->scrollS() - delta / tl_->pixelsPerSecond() * 0.6);
    e->accept();
}

void TabView::focusInEvent(QFocusEvent*) { update(); }
void TabView::focusOutEvent(QFocusEvent*) {
    ed_->clearDigits();
    update();
}

void TabView::keyPressEvent(QKeyEvent* e) {
    if (!ed_->handleKey(e)) QWidget::keyPressEvent(e);
}

void TabView::contextMenuEvent(QContextMenuEvent* e) {
    const TabNote* hit = noteAt(e->pos());
    if (hit && !c_->selection().count(hit->id)) ed_->selectNote(hit->id, false, false);
    if (!hit) ed_->setCaret(tickAtX(e->pos().x(), true), stringAtY(e->pos().y()));
    QMenu m(this);
    ed_->fillContextMenu(m, hit);
    m.exec(e->globalPos());
}

}  // namespace fl::ui
