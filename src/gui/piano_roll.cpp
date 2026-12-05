#include "gui/piano_roll.h"

#include <QContextMenuEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QSettings>
#include <QTimer>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

#include "core/pitch.h"
#include "guitar/fretboard.h"
#include "gui/controller.h"
#include "gui/tab_editor.h"
#include "gui/theme.h"
#include "gui/timeline.h"
#include "gui/waveform_view.h"

namespace fl::ui {

namespace {
constexpr int kRuler = 18;
constexpr double kMinKeyH = 7, kMaxKeyH = 40;
bool blackKey(int pitch) {
    const int pc = ((pitch % 12) + 12) % 12;
    return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
}
}  // namespace

PianoRollView::PianoRollView(Controller* controller, TimelineModel* timeline, QWidget* parent)
    : QWidget(parent), c_(controller), tl_(timeline) {
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setAttribute(Qt::WA_OpaquePaintEvent);
    keyH_ = std::clamp(QSettings().value("pianoRoll/keyHeight", 14.0).toDouble(), kMinKeyH, kMaxKeyH);
    connect(tl_, &TimelineModel::changed, this, qOverload<>(&QWidget::update));
    connect(c_, &Controller::fileChanged, this, [this] { centrePending_ = true; update(); });
    connect(c_, &Controller::projectChanged, this, [this] {
        // The first notes of a project (an analysis just finished): bring them into view.
        const bool hasNotes = !c_->project().notes.empty();
        if (hasNotes && !hadNotes_) centrePending_ = true;
        hadNotes_ = hasNotes;
        clampScroll();
        update();
    });
    connect(c_, &Controller::selectionChanged, this, [this] {
        revealPrimary();
        update();
    });
    connect(c_, &Controller::highlightChanged, this, qOverload<>(&QWidget::update));
    connect(c_, &Controller::playbackSettingsChanged, this, qOverload<>(&QWidget::update));
    connect(c_, &Controller::positionChanged, this, [this](double s) {
        const double x = tl_->xForTime(s);
        if (std::abs(x - lastPlayheadX_) >= 1.0) {
            const int a = static_cast<int>(std::floor(std::min(x, lastPlayheadX_))) - 7;
            const int b = static_cast<int>(std::ceil(std::max(x, lastPlayheadX_))) + 8;
            update(QRect(a, 0, b - a, height()));
            lastPlayheadX_ = x;
        }
    });
}

QStringList PianoRollView::snapNames() {
    return {tr("Grid (project)"), tr("Off"), tr("1/4"), tr("1/8"), tr("1/16"), tr("1/32"), tr("1/8 triplet"),
            tr("1/16 triplet")};
}

void PianoRollView::setEditor(TabEditor* editor) {
    ed_ = editor;
    connect(ed_, &TabEditor::ensureVisible, this, [this](Tick t) {
        if (isVisible()) tl_->ensureVisible(c_->project().tempoMap.ticksToSeconds(static_cast<double>(t)), false);
    });
}

void PianoRollView::setSnap(int index) {
    snap_ = std::clamp(index, 0, static_cast<int>(snapNames().size()) - 1);
    update();
}

// ------------------------------------------------------------------ geometry

int PianoRollView::lowPitch() const { return c_->project().instrument.lowestPitch(); }
int PianoRollView::highPitch() const { return c_->project().instrument.highestPitch(); }

double PianoRollView::rowH() const {
    const double avail = std::max(1, height() - kRuler);
    return std::max(keyH_, avail / rows());  // never leaves empty space below the lowest key
}

int PianoRollView::visibleRows() const {
    return std::max(1, static_cast<int>(std::floor((height() - kRuler) / rowH())));
}

void PianoRollView::clampScroll() { scrollRow_ = std::clamp(scrollRow_, 0, std::max(0, rows() - visibleRows())); }

double PianoRollView::pitchTop(int pitch) const { return kRuler + (highPitch() - pitch - scrollRow_) * rowH(); }

int PianoRollView::pitchAtY(double y) const {
    return highPitch() - scrollRow_ - static_cast<int>(std::floor((y - kRuler) / rowH()));
}

double PianoRollView::tickX(Tick t) const {
    return tl_->xForTime(c_->project().tempoMap.ticksToSeconds(static_cast<double>(t)));
}

double PianoRollView::ticksAtX(double x) const { return c_->project().tempoMap.secondsToTicks(tl_->timeForX(x)); }

Tick PianoRollView::snapTicks() const {
    static const Subdivision subs[] = {Subdivision::Quarter,      Subdivision::Eighth,        Subdivision::Sixteenth,
                                       Subdivision::ThirtySecond, Subdivision::EighthTriplet, Subdivision::SixteenthTriplet};
    if (snap_ == 0) return gridTicks(c_->project().settings.grid);
    if (snap_ == 1) return 0;
    return gridTicks(subs[snap_ - 2]);
}

Tick PianoRollView::snapped(double ticks, bool free) const {
    const Tick g = free ? 0 : snapTicks();
    if (g <= 0) return std::max<Tick>(0, static_cast<Tick>(std::llround(ticks)));
    return std::max<Tick>(0, static_cast<Tick>(std::floor(ticks / static_cast<double>(g) + 0.5)) * g);
}

Tick PianoRollView::snapDown(double ticks, bool free) const {
    const Tick g = free ? 0 : snapTicks();
    if (g <= 0) return std::max<Tick>(0, static_cast<Tick>(std::llround(ticks)));
    return std::max<Tick>(0, static_cast<Tick>(std::floor(ticks / static_cast<double>(g))) * g);
}

QRectF PianoRollView::noteRect(const TabNote& n) const {
    const double x0 = tickX(n.startTick), x1 = tickX(n.endTick());
    const double y = pitchTop(n.pitch);
    return QRectF(x0, y + 1, std::max(3.0, x1 - x0 - 1), rowH() - 2);
}

const TabNote* PianoRollView::noteAt(QPointF pos, Part* part) const {
    const TabNote* best = nullptr;
    for (const TabNote& n : c_->project().notes) {
        if (!fl::isVisible(c_->project(), n)) continue;
        const QRectF r = noteRect(n);
        if (!r.adjusted(-2, 0, 2, 0).contains(pos)) continue;
        best = &n;
        if (part) {
            const double edge = std::min(6.0, r.width() / 3);
            *part = pos.x() > r.right() - edge ? Part::RightEdge : pos.x() < r.left() + edge ? Part::LeftEdge : Part::Body;
        }
    }
    return best;
}

void PianoRollView::selectOnly(const std::string& id) { c_->select(IdSet{id}, id); }

IdSet PianoRollView::rubberSelection() const {
    IdSet ids = rubberAdd_ ? rubberBase_ : IdSet{};
    for (const TabNote& n : c_->project().notes)
        if (fl::isVisible(c_->project(), n) && rubber_.intersects(noteRect(n))) ids.insert(n.id);
    return ids;
}

// A single note selected elsewhere (F3 review, Home/End, the Note panel) is scrolled into
// view, in time and in pitch. Selections made here are already visible.
void PianoRollView::revealPrimary() {
    if (!isVisible() || drag_ != Drag::None || c_->selection().size() != 1) return;
    const TabNote* n = c_->primaryTabNote();
    if (!n) return;
    const QRectF r = noteRect(*n);
    if (r.bottom() < kRuler || r.top() > height()) {
        scrollRow_ = static_cast<int>(std::lround(highPitch() - n->pitch - visibleRows() / 2.0));
        clampScroll();
    }
    if (r.right() < tl_->leftMargin() || r.left() > width()) tl_->ensureVisible(n->onsetS, false);
}

void PianoRollView::setHoverPitch(int pitch) {
    if (pitch == hoverPitch_) return;
    hoverPitch_ = pitch;
    update();
}

void PianoRollView::zoomRows(double factor, double anchorY) {
    if (anchorY < kRuler || anchorY > height()) anchorY = kRuler + (height() - kRuler) / 2.0;
    const int anchorPitch = pitchAtY(anchorY);
    const double next = std::clamp(rowH() * factor, kMinKeyH, kMaxKeyH);
    if (std::abs(next - keyH_) < 0.01 && std::abs(rowH() - next) < 0.01) return;
    keyH_ = next;
    QSettings().setValue("pianoRoll/keyHeight", keyH_);
    // Keep the pitch under the anchor at the same height on screen.
    scrollRow_ = highPitch() - anchorPitch - static_cast<int>(std::floor((anchorY - kRuler) / rowH()));
    clampScroll();
    emit hint(tr("Key height %1 px - Alt+wheel on the keys or on empty space, or Ctrl+Alt+wheel anywhere")
                  .arg(std::lround(rowH())));
    update();
}

void PianoRollView::showVelocity(const std::string& id, double velocity) {
    velocityNote_ = id;
    velocityShown_ = velocity;
    const int ticket = ++velocityTicket_;
    QTimer::singleShot(1200, this, [this, ticket] {
        if (ticket != velocityTicket_) return;
        velocityNote_.clear();
        update();
    });
    update();
}

void PianoRollView::leaveEvent(QEvent*) { setHoverPitch(-1); }

void PianoRollView::resizeEvent(QResizeEvent*) {
    tl_->setViewWidth(width());
    clampScroll();
}

// Scrolls so the notes (or, without notes, the middle of the guitar's range) are centred.
void PianoRollView::centreOnNotes() {
    centrePending_ = false;
    const auto& notes = c_->project().notes;
    double mid = (lowPitch() + highPitch()) / 2.0;
    if (!notes.empty()) {
        int lo = 999, hi = -999;
        for (const auto& n : notes) {
            lo = std::min(lo, n.pitch);
            hi = std::max(hi, n.pitch);
        }
        mid = (lo + hi) / 2.0;
    }
    scrollRow_ = static_cast<int>(std::lround(highPitch() - mid - visibleRows() / 2.0));
    clampScroll();
}

// ------------------------------------------------------------------ painting

void PianoRollView::paintEvent(QPaintEvent* ev) {
    if (centrePending_ && height() > 100) centreOnNotes();
    const Palette& pal = colors();
    const Project& proj = c_->project();
    QPainter p(this);
    p.setClipRect(ev->rect());
    p.fillRect(rect(), pal.surface);
    const int gutter = static_cast<int>(tl_->leftMargin());
    const double rh = rowH();
    const QRect area(gutter, kRuler, width() - gutter, height() - kRuler);

    // Pitch rows: black-key rows darker, a stronger line above every C.
    QColor dark = pal.window;
    dark.setAlpha(pal.dark ? 120 : 40);
    const int top = highPitch() - scrollRow_;
    for (int pitch = top; pitch >= lowPitch() && pitchTop(pitch) < height(); --pitch) {
        const QRectF row(gutter, pitchTop(pitch), width() - gutter, rh);
        if (blackKey(pitch)) p.fillRect(row, dark);
        if (pitch == hoverPitch_ && drag_ == Drag::None) {
            QColor hover = pal.accent;
            hover.setAlpha(pal.dark ? 22 : 18);
            p.fillRect(row, hover);
        }
        if (pitch % 12 == 0) {
            p.setPen(QPen(pal.borderStrong, 1));
            p.drawLine(QPointF(gutter, row.bottom()), QPointF(width(), row.bottom()));
        } else {
            p.setPen(QPen(pal.beatLine, 1));
            p.drawLine(QPointF(gutter, row.bottom()), QPointF(width(), row.bottom()));
        }
    }
    // Snap grid (faint) under the beat and bar lines.
    p.setClipRect(area.intersected(ev->rect()));
    if (const Tick g = snapTicks(); g > 0) {
        const double t0 = std::max(0.0, ticksAtX(gutter)), t1 = ticksAtX(width());
        const double px = tickX(g) - tickX(0);
        if (px >= 8) {
            QColor faint = pal.beatLine;
            faint.setAlpha(110);
            p.setPen(QPen(faint, 1, Qt::DotLine));
            for (Tick t = static_cast<Tick>(t0 / static_cast<double>(g)) * g; static_cast<double>(t) <= t1; t += g) {
                const double x = tickX(t);
                p.drawLine(QPointF(x, kRuler), QPointF(x, height()));
            }
        }
    }
    paintBeatGrid(p, *tl_, *c_, area, false);
    // Loop range
    if (const auto& lr = c_->loopRange()) {
        QColor loop = pal.info;
        loop.setAlpha(c_->loopEnabled() ? 30 : 14);
        p.fillRect(QRectF(QPointF(tl_->xForTime(lr->first), kRuler), QPointF(tl_->xForTime(lr->second), height())), loop);
    }

    // Notes
    p.setRenderHint(QPainter::Antialiasing);
    // While a rubber band is dragged, the notes it would select are shown selected.
    const IdSet sel = drag_ == Drag::Rubber && moved_ ? rubberSelection() : c_->selection();
    p.setFont(uiFont(rh >= 13 ? 7.5 : 6.5));
    auto paintNote = [&](const QRectF& r, const TabNote& n, bool selected, bool ghost) {
        QColor fill = n.source == NoteSource::Detected ? confidenceColor(n.confidence) : pal.edited;
        if (selected) fill = pal.accent;
        fill.setAlpha(ghost ? 90 : 215);
        p.setPen(QPen(ghost ? pal.accent : fill.darker(170), ghost ? 1.5 : 1));
        p.setBrush(fill);
        p.drawRoundedRect(r, 2.5, 2.5);
        if (!ghost && r.height() >= 6) {
            // Velocity: a bar along the bottom of the note, its full length at 100 %.
            QColor vc = selected ? pal.onAccent : (pal.dark ? QColor(20, 20, 20) : QColor(255, 255, 255));
            vc.setAlpha(150);
            const double h = rh >= 14 ? 2.5 : 1.5;
            p.setPen(Qt::NoPen);
            p.setBrush(vc);
            p.drawRoundedRect(QRectF(r.left() + 2, r.bottom() - h - 1.5,
                                     std::max(1.5, (r.width() - 4) * std::clamp(n.velocity, 0.0, 1.0)), h),
                              h / 2, h / 2);
        }
        if (!ghost && c_->highlightHard() && c_->isHard(n.id)) {
            p.setPen(QPen(pal.lowConfidence, 2));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(r.adjusted(-1, -1, 1, 1), 3, 3);
        }
        if (!ghost && r.width() > 22 && rh >= 10) {
            // Where the tab plays it: string/fret.
            p.setPen(selected ? pal.onAccent : (pal.dark ? QColor(20, 20, 20) : QColor(255, 255, 255)));
            p.drawText(r.adjusted(3, 0, -1, 0), Qt::AlignVCenter | Qt::AlignLeft,
                       QString("%1/%2").arg(n.position.string).arg(n.position.fret));
        }
    };
    for (const TabNote& n : proj.notes) {
        if (!fl::isVisible(proj, n)) continue;
        const QRectF r = noteRect(n);
        if (r.right() < gutter || r.left() > width() || r.bottom() < kRuler || r.top() > height()) continue;
        const bool selected = sel.count(n.id) > 0;
        const bool dragging = selected && drag_ == Drag::Move && moved_;
        const bool resizing = n.id == dragNote_ && (drag_ == Drag::ResizeLeft || drag_ == Drag::ResizeRight) && moved_;
        paintNote(r, n, selected, false);
        if (dragging) {
            TabNote g = n;
            g.startTick = std::max<Tick>(0, n.startTick + deltaTicks_);
            g.pitch = n.pitch + deltaPitch_;
            paintNote(noteRect(g), g, true, true);
        } else if (resizing) {
            TabNote g = n;
            g.startTick = spanStart_;
            g.durationTicks = spanLength_;
            paintNote(noteRect(g), g, true, true);
        }
    }
    if (drag_ == Drag::Create) {
        TabNote g;
        g.pitch = createPitch_;
        g.startTick = createStart_;
        g.durationTicks = createEnd_ - createStart_;
        g.source = NoteSource::Added;
        paintNote(noteRect(g), g, true, true);
    }
    // The velocity just set with Alt+wheel, in a small label above the note.
    if (!velocityNote_.empty())
        if (const TabNote* n = findNote(proj, velocityNote_)) {
            const QRectF r = noteRect(*n);
            p.setFont(uiFont(8, true));
            const QString text = tr("Velocity %1").arg(std::lround(velocityShown_ * 100));
            const QSizeF sz(p.fontMetrics().horizontalAdvance(text) + 12, p.fontMetrics().height() + 4);
            QRectF label(QPointF(r.left(), r.top() - sz.height() - 3), sz);
            if (label.top() < kRuler + 1) label.moveTop(r.bottom() + 3);
            p.setPen(Qt::NoPen);
            p.setBrush(pal.raised);
            p.drawRoundedRect(label, 4, 4);
            p.setBrush(pal.accent);  // a level gauge along the label's bottom
            p.drawRoundedRect(QRectF(label.left() + 3, label.bottom() - 3, (label.width() - 6) * velocityShown_, 2), 1, 1);
            p.setPen(pal.text);
            p.drawText(label.adjusted(0, -1, 0, -2), Qt::AlignCenter, text);
        }
    if (drag_ == Drag::Rubber && !rubber_.isEmpty()) {
        QColor f = pal.accent;
        f.setAlpha(30);
        p.setPen(QPen(pal.accent, 1, Qt::DashLine));
        p.setBrush(f);
        p.drawRect(rubber_);
    }
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setClipRect(ev->rect());

    // Keyboard in the gutter
    p.fillRect(QRect(0, kRuler, gutter, height() - kRuler), pal.panel);
    p.setFont(uiFont(6.5));
    for (int pitch = top; pitch >= lowPitch() && pitchTop(pitch) < height(); --pitch) {
        const QRectF key(0, pitchTop(pitch), gutter - 1, rh);
        if (key.bottom() < kRuler) continue;
        const bool black = blackKey(pitch);
        QColor keyColor = black ? QColor(35, 35, 38) : QColor(222, 222, 216);
        if (pitch == hoverPitch_) keyColor = black ? pal.accent.darker(160) : pal.accent.lighter(150);
        p.fillRect(key.adjusted(0, 0, black ? -gutter * 0.35 : 0, 0), keyColor);
        p.setPen(QColor(120, 120, 120));
        p.drawLine(QPointF(0, key.bottom()), QPointF(gutter - 1, key.bottom()));
        if ((pitch % 12 == 0 || pitch == hoverPitch_) && rh >= 8) {
            p.setPen(black ? pal.text : QColor(60, 60, 60));  // a black key's label sits beside it
            p.drawText(key.adjusted(2, 0, -3, 0), Qt::AlignVCenter | Qt::AlignRight,
                       QString::fromStdString(noteName(pitch)));
        }
    }
    p.setPen(pal.border);
    p.drawLine(gutter - 1, kRuler, gutter - 1, height());

    // Ruler
    const QRect ruler(0, 0, width(), kRuler);
    p.fillRect(ruler, pal.panel);
    p.setClipRect(QRect(gutter, 0, width() - gutter, kRuler).intersected(ev->rect()));
    paintBeatGrid(p, *tl_, *c_, QRect(gutter, 0, width() - gutter, kRuler), true);
    p.setClipRect(ev->rect());
    p.setPen(pal.border);
    p.drawLine(0, kRuler - 1, width(), kRuler - 1);

    // Playhead
    const double px = tl_->xForTime(c_->positionS());
    if (px >= gutter && px <= width()) {
        p.setPen(QPen(pal.accent, 1.5));
        p.drawLine(QPointF(px, 0), QPointF(px, height()));
        p.setRenderHint(QPainter::Antialiasing);
        p.setBrush(pal.accent);
        p.setPen(Qt::NoPen);
        const QPointF tri[3] = {{px - 5, 0}, {px + 5, 0}, {px, 7}};
        p.drawPolygon(tri, 3);
    }
}

// ------------------------------------------------------------------ mouse

void PianoRollView::mousePressEvent(QMouseEvent* e) {
    setFocus();
    pressPos_ = e->position();
    moved_ = false;
    deltaTicks_ = 0;
    deltaPitch_ = 0;
    clone_ = false;
    toggleNote_.clear();
    if (e->button() == Qt::MiddleButton) {  // pan
        drag_ = Drag::Pan;
        panScrollS_ = tl_->scrollS();
        panRow_ = scrollRow_;
        setCursor(Qt::ClosedHandCursor);
        return;
    }
    if (e->button() != Qt::LeftButton) return;
    const bool free = e->modifiers() & Qt::AltModifier;
    const bool ctrl = e->modifiers() & Qt::ControlModifier, shift = e->modifiers() & Qt::ShiftModifier;
    const int gutter = static_cast<int>(tl_->leftMargin());
    if (pressPos_.y() < kRuler) {
        drag_ = Drag::Seek;
        c_->seek(std::max(0.0, tl_->timeForX(pressPos_.x())));
        return;
    }
    const int pitch = pitchAtY(pressPos_.y());
    if (pressPos_.x() < gutter) {  // the keyboard: hear the pitch
        const auto pos = candidatePositions(pitch, c_->project().instrument);
        if (!pos.empty()) c_->previewNote(pitch, pos.front());
        return;
    }
    Part part = Part::None;
    const TabNote* n = noteAt(pressPos_, &part);
    // Ctrl+drag selects with a rectangle wherever it starts (FL Studio); Ctrl+Shift adds to
    // the selection. A Ctrl+click on a note without moving toggles that note.
    if (ctrl || (shift && !n)) {
        drag_ = Drag::Rubber;
        rubber_ = QRectF(pressPos_, QSizeF(0, 0));
        rubberAdd_ = ctrl && shift;
        rubberBase_ = c_->selection();
        if (n && ctrl) toggleNote_ = n->id;
        return;
    }
    if (n) {
        dragNote_ = n->id;
        lastLength_ = n->durationTicks;  // new notes get this length (FL Studio)
        if (shift) {
            // Shift+drag copies the note (the selection, if it is part of it); a Shift+click
            // without moving toggles it in the selection.
            clone_ = true;
            if (c_->selection().count(n->id)) {
                toggleNote_ = n->id;  // removed again on a click
            } else {
                IdSet s = c_->selection();
                s.insert(n->id);
                c_->select(s, n->id);
            }
            drag_ = Drag::Move;
            lastPreviewPitch_ = n->pitch;
            return;
        }
        if (!c_->selection().count(n->id)) selectOnly(n->id);
        spanStart_ = n->startTick;
        spanLength_ = n->durationTicks;
        drag_ = part == Part::RightEdge ? Drag::ResizeRight : part == Part::LeftEdge ? Drag::ResizeLeft : Drag::Move;
        if (drag_ == Drag::Move) {
            c_->previewNote(n->pitch, n->position);
            lastPreviewPitch_ = n->pitch;
        }
        return;
    }
    // Draw a new note.
    if (pitch < lowPitch() || pitch > highPitch()) return;
    const auto pos = candidatePositions(pitch, c_->project().instrument);
    if (pos.empty()) return;
    c_->clearSelection();
    drag_ = Drag::Create;
    createPitch_ = pitch;
    createStart_ = snapDown(ticksAtX(pressPos_.x()), free);
    const Tick g = free ? 0 : snapTicks();
    createEnd_ = createStart_ + (lastLength_ > 0 ? lastLength_ : g > 0 ? g : kPPQ / 2);
    c_->previewNote(pitch, pos.front());
    update();
}

void PianoRollView::mouseMoveEvent(QMouseEvent* e) {
    const QPointF pos = e->position();
    const bool free = e->modifiers() & Qt::AltModifier;
    if (drag_ == Drag::None) {
        Part part = Part::None;
        const TabNote* n = pos.y() >= kRuler ? noteAt(pos, &part) : nullptr;
        const bool ctrl = e->modifiers() & Qt::ControlModifier, shift = e->modifiers() & Qt::ShiftModifier;
        if (ctrl && pos.y() >= kRuler && pos.x() >= tl_->leftMargin()) setCursor(Qt::CrossCursor);
        else if (n && shift) setCursor(Qt::DragCopyCursor);
        else if (n && (part == Part::LeftEdge || part == Part::RightEdge)) setCursor(Qt::SizeHorCursor);
        else if (n) setCursor(Qt::SizeAllCursor);
        else if (pos.x() >= tl_->leftMargin() && pos.y() >= kRuler) setCursor(Qt::CrossCursor);
        else setCursor(Qt::ArrowCursor);
        setHoverPitch(pos.y() >= kRuler ? pitchAtY(pos.y()) : -1);
        if (n) {
            emit hint(tr("%1 on string %2, fret %3, velocity %4 - drag to move, Shift+drag to copy, drag an edge to "
                         "resize, Alt+wheel = velocity")
                          .arg(QString::fromStdString(noteName(n->pitch)))
                          .arg(n->position.string)
                          .arg(n->position.fret)
                          .arg(std::lround(n->velocity * 100)));
        } else if (pos.y() >= kRuler && pos.x() >= tl_->leftMargin()) {
            emit hint(tr("%1 - click to add a note (drag for a longer one), Ctrl+drag to select, middle button to pan")
                          .arg(QString::fromStdString(noteName(pitchAtY(pos.y())))));
        } else if (pos.y() >= kRuler) {
            emit hint(tr("%1 - click a key to hear it").arg(QString::fromStdString(noteName(pitchAtY(pos.y())))));
        }
        return;
    }
    if ((pos - pressPos_).manhattanLength() > 3) moved_ = true;
    const Tick minLen = std::max<Tick>(free ? kPPQ / 32 : snapTicks(), kPPQ / 32);
    switch (drag_) {
    case Drag::Seek:
        c_->seek(std::max(0.0, tl_->timeForX(pos.x())));
        break;
    case Drag::Pan:
        tl_->setScroll(panScrollS_ - (pos.x() - pressPos_.x()) / tl_->pixelsPerSecond());
        scrollRow_ = panRow_ - static_cast<int>(std::lround((pos.y() - pressPos_.y()) / rowH()));
        clampScroll();
        update();
        break;
    case Drag::Create: {
        if (!moved_) break;  // a click keeps the default length
        const Tick end = snapped(ticksAtX(pos.x()), free);
        createEnd_ = std::max(createStart_ + minLen, end);
        update();
        break;
    }
    case Drag::Move: {
        const TabNote* n = findNote(c_->project(), dragNote_);
        if (!n || !moved_) break;
        if (clone_) setCursor(Qt::DragCopyCursor);
        const double dt = ticksAtX(pos.x()) - ticksAtX(pressPos_.x());
        deltaTicks_ = snapped(static_cast<double>(n->startTick) + dt, free) - n->startTick;
        deltaPitch_ = pitchAtY(pos.y()) - pitchAtY(pressPos_.y());
        const int target = n->pitch + deltaPitch_;
        if (target != lastPreviewPitch_ && target >= lowPitch() && target <= highPitch()) {
            const auto cand = candidatePositions(target, c_->project().instrument);
            if (!cand.empty()) c_->previewNote(target, cand.front());
            lastPreviewPitch_ = target;
        }
        update();
        break;
    }
    case Drag::ResizeRight: {
        const TabNote* n = findNote(c_->project(), dragNote_);
        if (!n) break;
        spanStart_ = n->startTick;
        spanLength_ = std::max(minLen, snapped(ticksAtX(pos.x()), free) - n->startTick);
        update();
        break;
    }
    case Drag::ResizeLeft: {
        const TabNote* n = findNote(c_->project(), dragNote_);
        if (!n) break;
        const Tick end = n->endTick();
        spanStart_ = std::min(end - minLen, snapped(ticksAtX(pos.x()), free));
        spanLength_ = end - spanStart_;
        update();
        break;
    }
    case Drag::Rubber:
        rubber_ = QRectF(pressPos_, pos).normalized();
        update();
        break;
    default:
        break;
    }
}

void PianoRollView::mouseReleaseEvent(QMouseEvent* e) {
    const Drag d = drag_;
    drag_ = Drag::None;
    switch (d) {
    case Drag::Create: {
        std::string id;
        const Tick start = createStart_, len = createEnd_ - createStart_;
        const int pitch = createPitch_;
        if (c_->edit(tr("Add note"), [&](Project& p) { id = addPitchNote(p, start, pitch, len); }) && !id.empty()) {
            selectOnly(id);
            lastLength_ = len;
        }
        break;
    }
    case Drag::Pan:
        setCursor(Qt::CrossCursor);
        break;
    case Drag::Move:
        if (clone_) {
            setCursor(Qt::SizeAllCursor);
            if (moved_ && (deltaTicks_ != 0 || deltaPitch_ != 0)) {
                const IdSet ids = c_->selection();
                const Tick dt = deltaTicks_;
                const int dp = deltaPitch_;
                std::vector<std::string> copies;
                if (c_->edit(ids.size() > 1 ? tr("Copy notes") : tr("Copy note"),
                             [&](Project& p) { copies = duplicateNotes(p, ids, dt, dp); }) &&
                    !copies.empty())
                    c_->select(IdSet(copies.begin(), copies.end()), copies.front());
            } else if (!moved_ && !toggleNote_.empty()) {
                IdSet s = c_->selection();
                s.erase(toggleNote_);
                c_->select(s, s.empty() ? std::string() : *s.begin());
            }
            break;
        }
        if (moved_ && (deltaTicks_ != 0 || deltaPitch_ != 0)) {
            const IdSet ids = c_->selection();
            const Tick dt = deltaTicks_;
            const int dp = deltaPitch_;
            c_->edit(ids.size() > 1 ? tr("Move notes") : tr("Move note"),
                     [&](Project& p) { movePitchNotes(p, ids, dt, dp); });
        } else if (!moved_ && !(e->modifiers() & Qt::ControlModifier)) {
            selectOnly(dragNote_);
        }
        break;
    case Drag::ResizeLeft:
    case Drag::ResizeRight:
        if (moved_) {
            const std::string id = dragNote_;
            const Tick s = spanStart_, l = spanLength_;
            if (c_->edit(tr("Resize note"), [&](Project& p) { setNoteSpan(p, id, s, l); })) lastLength_ = l;
        }
        break;
    case Drag::Rubber: {
        if (!moved_) {
            // A click: Ctrl+click on a note toggles it, a click on empty space clears.
            IdSet s = rubberBase_;
            if (!toggleNote_.empty()) {
                if (s.count(toggleNote_)) s.erase(toggleNote_);
                else s.insert(toggleNote_);
                c_->select(s, s.count(toggleNote_) ? toggleNote_ : s.empty() ? std::string() : *s.begin());
            } else if (!rubberAdd_) {
                c_->clearSelection();
            }
            rubber_ = {};
            break;
        }
        const IdSet ids = rubberSelection();
        std::string primary;
        for (const TabNote& n : c_->project().notes)  // the earliest selected note
            if (ids.count(n.id)) {
                primary = n.id;
                break;
            }
        c_->select(ids, primary);
        emit hint(tr("%n note(s) selected", nullptr, static_cast<int>(ids.size())));
        rubber_ = {};
        break;
    }
    default:
        break;
    }
    deltaTicks_ = 0;
    deltaPitch_ = 0;
    update();
}

void PianoRollView::wheelEvent(QWheelEvent* e) {
    const double t = tl_->timeForX(e->position().x());
    // (Windows turns an Alt+wheel into a horizontal wheel: take whichever axis moved.)
    const double delta = e->angleDelta().y() != 0 ? e->angleDelta().y() : e->angleDelta().x();
    const bool alt = e->modifiers() & Qt::AltModifier, ctrl = e->modifiers() & Qt::ControlModifier;
    if (alt) {
        const QPointF pos = e->position();
        const TabNote* n = (!ctrl && pos.y() >= kRuler && pos.x() >= tl_->leftMargin()) ? noteAt(pos) : nullptr;
        if (n) {
            // Velocity, 5 % a notch, as FL Studio's Alt+wheel over a note. (Not Shift+Alt for
            // fine steps: that switches the keyboard layout on Windows.)
            const std::string id = n->id;
            const double v = c_->nudgeVelocity(id, delta / 120.0 * 0.05);
            if (v >= 0) {
                showVelocity(id, v);
                emit hint(tr("Velocity %1 % - Alt+wheel over a note; over a selected note it changes the whole "
                             "selection")
                              .arg(std::lround(v * 100)));
            }
        } else {
            zoomRows(std::pow(1.0015, delta), pos.y());
        }
        endAltWheel(this, e);
        e->accept();
        return;
    }
    if (ctrl) {
        tl_->zoom(std::pow(1.0015, delta), t);
    } else if (e->modifiers() & Qt::ShiftModifier) {
        scrollRow_ -= static_cast<int>(std::lround(delta / 40.0));
        clampScroll();
        update();
    } else {
        tl_->setScroll(tl_->scrollS() - delta / tl_->pixelsPerSecond() * 0.6);
    }
    e->accept();
}

void PianoRollView::keyPressEvent(QKeyEvent* e) {
    const IdSet ids = c_->selection();
    const Tick g = snapTicks() > 0 ? snapTicks() : gridTicks(c_->project().settings.grid);
    auto move = [&](Tick dt, int dp) {
        if (ids.empty()) return;
        c_->edit(dp != 0 ? tr("Transpose notes") : tr("Move notes"), [&](Project& p) { movePitchNotes(p, ids, dt, dp); });
        if (dp != 0)
            if (const TabNote* n = c_->primaryTabNote()) c_->previewNote(n->pitch, n->position);
    };
    switch (e->key()) {
    case Qt::Key_Delete:
    case Qt::Key_Backspace:
        if (!ids.empty()) c_->edit(tr("Delete notes"), [&](Project& p) { deleteNotes(p, ids); });
        return;
    case Qt::Key_Up:
        move(0, (e->modifiers() & Qt::ShiftModifier) ? 12 : 1);
        return;
    case Qt::Key_Down:
        move(0, (e->modifiers() & Qt::ShiftModifier) ? -12 : -1);
        return;
    case Qt::Key_Left:
        move(-g, 0);
        return;
    case Qt::Key_Right:
        move(g, 0);
        return;
    case Qt::Key_Escape:
        c_->clearSelection();
        return;
    case Qt::Key_A:
        if (e->modifiers() & Qt::ControlModifier) {
            IdSet all;
            for (const TabNote& n : c_->project().notes)
                if (fl::isVisible(c_->project(), n)) all.insert(n.id);
            c_->select(all, all.empty() ? std::string() : *all.begin());
            return;
        }
        break;
    case Qt::Key_H: case Qt::Key_P: case Qt::Key_Slash: case Qt::Key_B: case Qt::Key_N: case Qt::Key_R:
    case Qt::Key_L: case Qt::Key_S: case Qt::Key_J: case Qt::Key_Plus: case Qt::Key_Equal: case Qt::Key_Minus:
    case Qt::Key_Period: case Qt::Key_Return: case Qt::Key_Enter: case Qt::Key_Home: case Qt::Key_End:
        // The tab editor's commands: techniques, lock, split/merge, durations, play, first/last note.
        if (ed_ && ed_->handleKey(e)) return;
        break;
    default:
        break;
    }
    QWidget::keyPressEvent(e);
}

void PianoRollView::contextMenuEvent(QContextMenuEvent* e) {
    QMenu m(this);
    const TabNote* n = noteAt(e->pos());
    if (n) {
        if (!c_->selection().count(n->id)) selectOnly(n->id);
        const IdSet ids = c_->selection();
        const int pitch = n->pitch;
        const FretPosition pos = n->position;
        m.addAction(tr("Play Note"), this, [this, pitch, pos] { c_->previewNote(pitch, pos); });
        const bool locked = n->locked;
        m.addAction(locked ? tr("Let the Fingering Choose the String") : tr("Lock String and Fret"), this, [this, ids, locked] {
            c_->edit(locked ? tr("Unlock notes") : tr("Lock notes"), [&](Project& p) {
                setLocked(p, ids, !locked);
                if (locked) reoptimizeFingering(p);
            });
        });
        m.addSeparator();
        m.addAction(tr("Copy\tCtrl+C"), this, [this] { c_->copySelection(); });
        if (ed_) m.addAction(tr("Duplicate\tCtrl+D"), this, [this] { ed_->duplicateSelection(); });
        m.addAction(tr("Delete\tDel"), this, [this, ids] { c_->edit(tr("Delete notes"), [&](Project& p) { deleteNotes(p, ids); }); });
    } else {
        const double t = std::max(0.0, tl_->timeForX(e->pos().x()));
        m.addAction(tr("Play from Here"), this, [this, t] {
            c_->seek(t);
            c_->play();
        });
        QAction* paste = m.addAction(tr("Paste Here"), this, [this, x = e->pos().x()] { c_->paste(snapped(ticksAtX(x), false)); });
        paste->setEnabled(c_->canPaste());
    }
    m.exec(e->globalPos());
}

}  // namespace fl::ui
