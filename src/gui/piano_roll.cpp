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
#include <tuple>

#include "core/pitch.h"
#include "guitar/fretboard.h"
#include "gui/controller.h"
#include "gui/recorder.h"
#include "gui/tab_editor.h"
#include "gui/theme.h"
#include "gui/timeline.h"
#include "gui/transcribing.h"
#include "gui/waveform_view.h"

namespace fl::ui {

namespace {
constexpr int kRuler = 18;
constexpr double kMinKeyH = 7, kMaxKeyH = 40;
constexpr int kLaneH = 76, kLaneGap = 5;  // velocity lane height and the gap above it
constexpr int kBottomPad = 6;  // an empty strip under the lowest key shows where the roll ends
bool blackKey(int pitch) {
    const int pc = ((pitch % 12) + 12) % 12;
    return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
}

QRect pixelRect(const QRectF& r) {
    const int x0 = qRound(r.left()), y0 = qRound(r.top());
    return QRect(x0, y0, std::max(1, qRound(r.right()) - x0), std::max(1, qRound(r.bottom()) - y0));
}

// A note without antialiasing: pixel-aligned, the corner pixels left out so it reads as
// rounded, a border `bw` px wide. Plain rectangle fills are some 20 times cheaper than an
// antialiased rounded rectangle, which matters with hundreds of notes in view (a whole
// song selected and dragged).
void drawNoteBox(QPainter& p, const QRect& r, const QColor& fill, const QColor& border, int bw) {
    if (r.width() < 4 || r.height() < 4) {
        p.fillRect(r, border);
        return;
    }
    p.fillRect(r.adjusted(bw, bw, -bw, -bw), fill);
    p.fillRect(QRect(r.left() + 1, r.top(), r.width() - 2, bw), border);
    p.fillRect(QRect(r.left() + 1, r.bottom() - bw + 1, r.width() - 2, bw), border);
    p.fillRect(QRect(r.left(), r.top() + 1, bw, r.height() - 2), border);
    p.fillRect(QRect(r.right() - bw + 1, r.top() + 1, bw, r.height() - 2), border);
}
}  // namespace

const QStaticText& PianoRollView::fretLabel(int string, int fret) const {
    const int key = string * 1000 + fret;
    auto it = labels_.find(key);
    if (it == labels_.end()) {
        QStaticText t(QString("%1/%2").arg(string).arg(fret));
        t.setTextFormat(Qt::PlainText);
        it = labels_.insert(key, t);
    }
    return *it;
}

const QPixmap& PianoRollView::laneDot(const QColor& c, bool big) const {
    const qreal dpr = devicePixelRatioF();
    const quint64 key = (static_cast<quint64>(c.rgba()) << 1) | (big ? 1u : 0u);
    auto it = dots_.find(key);
    if (it == dots_.end() || !qFuzzyCompare(it->devicePixelRatio(), dpr)) {
        const double rad = big ? 3.6 : 3.0;
        const int side = 10;
        QPixmap pm(static_cast<int>(std::ceil(side * dpr)), static_cast<int>(std::ceil(side * dpr)));
        pm.setDevicePixelRatio(dpr);
        pm.fill(Qt::transparent);
        QPainter q(&pm);
        q.setRenderHint(QPainter::Antialiasing);
        q.setPen(Qt::NoPen);
        q.setBrush(c);
        q.drawEllipse(QPointF(side / 2.0, side / 2.0), rad, rad);
        q.end();
        it = dots_.insert(key, pm);
    }
    return *it;
}

PianoRollView::PianoRollView(Controller* controller, TimelineModel* timeline, QWidget* parent)
    : QWidget(parent), c_(controller), tl_(timeline) {
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setAttribute(Qt::WA_OpaquePaintEvent);
    keyH_ = std::clamp(QSettings().value("pianoRoll/keyHeight", 14.0).toDouble(), kMinKeyH, kMaxKeyH);
    lane_ = QSettings().value("pianoRoll/velocityLane", true).toBool();
    connect(tl_, &TimelineModel::changed, this, qOverload<>(&QWidget::update));
    connect(c_, &Controller::fileChanged, this, [this] { centrePending_ = true; update(); });
    connect(c_, &Controller::projectChanged, this, [this] {
        // A tuning that changes the highest pitch (drawing below the tuning can switch it)
        // moves every row: scroll by the same amount, so the notes stay where they were.
        const int high = highPitch();
        if (lastHighPitch_ >= 0 && high != lastHighPitch_) scrollRow_ += high - lastHighPitch_;
        lastHighPitch_ = high;
        // The first notes of a project (an analysis just finished): bring them into view, but
        // only when none is in view already (a note drawn here is where you drew it).
        const bool hasNotes = !c_->project().notes.empty();
        if (hasNotes && !hadNotes_ && !anyNoteInView()) centrePending_ = true;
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
    // The live notes of a take being recorded (Description.md "Runde 21"): ten repaints a second.
    connect(c_->recorder(), &Recorder::liveUpdated, this, [this, n = 0]() mutable {
        if (!c_->recorder()->active() || ++n % 3 == 0) {
            followLiveNotes();
            update();
        }
    });
    connect(c_->recorder(), &Recorder::stateChanged, this, qOverload<>(&QWidget::update));
    followTranscribing(
        this, c_, tl_,
        [this] { return QRectF(tl_->leftMargin(), kRuler, width() - tl_->leftMargin(), rollBottom() - kRuler); }, false);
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

// Down to the lowest preset tuning (Drop D on six strings): rows below the current tuning are
// shaded, and drawing there picks the tuning that reaches the note.
int PianoRollView::lowPitch() const { return lowestPresetPitch(c_->project().instrument); }
int PianoRollView::highPitch() const { return c_->project().instrument.highestPitch(); }

double PianoRollView::rowH() const {
    const double avail = std::max(1, rollBottom() - kRuler - kBottomPad);
    return std::max(keyH_, avail / rows());  // never leaves empty space below the lowest key
}

int PianoRollView::visibleRows() const {
    return std::max(1, static_cast<int>(std::floor((rollBottom() - kRuler - kBottomPad) / rowH())));
}

int PianoRollView::rollBottom() const {
    // The lane gives way when the view is too short for both.
    return lane_ && height() >= kRuler + 140 ? height() - kLaneH : height();
}

QRectF PianoRollView::laneRect() const {
    if (rollBottom() == height()) return {};
    const double gutter = tl_->leftMargin();
    return QRectF(gutter, rollBottom() + kLaneGap, width() - gutter, kLaneH - kLaneGap);
}

void PianoRollView::setVelocityLane(bool on) {
    if (on == lane_) return;
    lane_ = on;
    QSettings().setValue("pianoRoll/velocityLane", on);
    clampScroll();
    update();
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
    if (r.bottom() < kRuler || r.top() > rollBottom()) {
        scrollRow_ = static_cast<int>(std::lround(highPitch() - n->pitch - visibleRows() / 2.0));
        clampScroll();
    }
    if (r.right() < tl_->leftMargin() || r.left() > width()) tl_->ensureVisible(n->onsetS, false);
}

void PianoRollView::setHoverPitch(int pitch) {
    if (pitch == hoverPitch_) return;
    hoverPitch_ = pitch;
    const Instrument& inst = c_->project().instrument;
    QString tip;
    if (pitch >= lowPitch() && pitch < inst.lowestPitch())
        if (const auto t = tuningReaching(inst, pitch))
            tip = tr("%1 is below the current tuning (%2): drawing a note here switches to %3")
                      .arg(QString::fromStdString(noteName(pitch)), QString::fromStdString(inst.tuning.name),
                           QString::fromStdString(t->name));
    setToolTip(tip);
    update();
}

void PianoRollView::zoomRows(double factor, double anchorY) {
    if (anchorY < kRuler || anchorY > rollBottom()) anchorY = kRuler + (rollBottom() - kRuler) / 2.0;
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

int PianoRollView::topVisiblePitch() const { return highPitch() - scrollRow_; }

bool PianoRollView::anyNoteInView() const {
    if (height() <= 100) return false;
    for (const TabNote& n : c_->project().notes) {
        const double top = pitchTop(n.pitch);
        if (top >= kRuler - 1 && top + rowH() <= rollBottom() + 1) return true;
    }
    return false;
}

// While recording: a live note above or below the rows in view scrolls them (the least it
// takes), unless you are dragging something.
void PianoRollView::followLiveNotes() {
    if (!c_->recorder()->active() || drag_ != Drag::None || !isVisible()) return;
    int lo = 999, hi = -999;
    for (const LiveNote& n : c_->recorder()->liveNotes()) {
        lo = std::min(lo, n.pitch);
        hi = std::max(hi, n.pitch);
    }
    if (hi < lo) return;
    const int top = highPitch() - scrollRow_, rowsShown = std::max(1, visibleRows() - 1);
    const int bottom = top - rowsShown + 1;
    const int before = scrollRow_;
    if (hi > top) scrollRow_ -= hi - top + 1;
    else if (lo < bottom) scrollRow_ += std::min(bottom - lo + 1, std::max(0, top - hi));  // keep the highest in view
    clampScroll();
    if (scrollRow_ != before) update();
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

// `d` is the note whose edge is dragged; `left` says which edge (passed in, because the
// release handler has already cleared drag_).
double PianoRollView::seekTime(double x, bool free) const {
    // The playhead snaps to the piano roll's grid, Alt: free (FL Studio).
    if (free) return std::max(0.0, tl_->timeForX(x));
    return std::max(0.0, c_->project().tempoMap.ticksToSeconds(static_cast<double>(snapped(ticksAtX(x), false))));
}

std::optional<NoteJunction> PianoRollView::junctionAt(QPointF pos) const {
    Part part = Part::None;
    const TabNote* n = noteAt(pos, &part);
    if (!n || (part != Part::LeftEdge && part != Part::RightEdge)) return std::nullopt;
    const Project& proj = c_->project();
    IdSet among;
    if (c_->selection().size() > 1 && c_->selection().count(n->id)) {
        among = c_->selection();
    } else {
        for (const TabNote& m : proj.notes)
            if (fl::isVisible(proj, m)) among.insert(m.id);
    }
    // The edge under the mouse: the right edge is where the note ends, the left where it starts.
    NoteJunction j = findJunction(proj, part == Part::RightEdge ? n->endTick() : n->startTick, among);
    if (!j.valid()) return std::nullopt;
    return j;
}

std::pair<Tick, Tick> PianoRollView::resizedSpan(const TabNote& n, const TabNote& d, bool left) const {
    const Tick minLen = std::max<Tick>(resizeMin_, kPPQ / 32);
    if (left) {
        const Tick shift = spanStart_ - d.startTick;
        const Tick start = std::clamp<Tick>(n.startTick + shift, 0, std::max<Tick>(0, n.endTick() - minLen));
        return {start, n.endTick() - start};
    }
    const Tick added = spanStart_ + spanLength_ - d.endTick();
    return {n.startTick, std::max(minLen, n.durationTicks + added)};
}

void PianoRollView::paintEvent(QPaintEvent* ev) {
    if (centrePending_ && height() > 100) centreOnNotes();
    const Palette& pal = colors();
    const Project& proj = c_->project();
    QPainter p(this);
    p.setClipRect(ev->rect());
    p.fillRect(rect(), pal.surface);
    const int gutter = static_cast<int>(tl_->leftMargin());
    const double rh = rowH();
    // The grid stops at the lowest key; the strip below it stays empty.
    const int gridBottom = std::min(rollBottom(), static_cast<int>(std::ceil(pitchTop(lowPitch()) + rh)));
    const QRect area(gutter, kRuler, width() - gutter, gridBottom - kRuler);

    // Pitch rows: black-key rows darker, a stronger line above every C.
    QColor dark = pal.window;
    dark.setAlpha(pal.dark ? 120 : 40);
    const int tuningLow = proj.instrument.lowestPitch();
    QColor below = pal.window;
    below.setAlpha(pal.dark ? 95 : 45);
    const int top = highPitch() - scrollRow_;
    for (int pitch = top; pitch >= lowPitch() && pitchTop(pitch) < rollBottom(); --pitch) {
        const QRectF row(gutter, pitchTop(pitch), width() - gutter, rh);
        if (blackKey(pitch)) p.fillRect(row, dark);
        if (pitch < tuningLow) p.fillRect(row, below);  // below the tuning: a flat, quieter shade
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
    // Where the tuning ends: one thin line over the quieter rows below it.
    if (tuningLow > lowPitch()) {
        const double y = pitchTop(tuningLow) + rh;
        if (y > kRuler && y < rollBottom()) {
            QColor edge = pal.textFaint;
            edge.setAlpha(pal.dark ? 110 : 90);
            p.setPen(QPen(edge, 1));
            p.drawLine(QPointF(gutter, y), QPointF(width(), y));
        }
    }
    // Below the lowest key: an empty strip and a firm line mark the end of the roll.
    if (const double end = pitchTop(lowPitch()) + rh; end < rollBottom() - 1) {
        p.fillRect(QRectF(0, end, width(), rollBottom() - end), pal.panel);
        p.setPen(QPen(pal.borderStrong, 1));
        p.drawLine(QPointF(0, end), QPointF(width(), end));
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
                p.drawLine(QPointF(x, kRuler), QPointF(x, rollBottom()));
            }
        }
    }
    paintBeatGrid(p, *tl_, *c_, area, false);
    // Loop range
    if (const auto& lr = c_->loopRange()) {
        QColor loop = pal.info;
        loop.setAlpha(c_->loopEnabled() ? 30 : 14);
        p.fillRect(QRectF(QPointF(tl_->xForTime(lr->first), kRuler), QPointF(tl_->xForTime(lr->second), rollBottom())), loop);
    }

    // Notes (drawn without antialiasing, see drawNoteBox; only those in the exposed area)
    // While a rubber band is dragged, the notes it would select are shown selected.
    IdSet rubberSel;
    if (drag_ == Drag::Rubber && moved_) rubberSel = rubberSelection();
    const IdSet& sel = drag_ == Drag::Rubber && moved_ ? rubberSel : c_->selection();
    const QFont noteFont = uiFont(rh >= 13 ? 7.5 : 6.5);
    if (noteFont != labelFont_) {
        labelFont_ = noteFont;
        labels_.clear();
    }
    p.setFont(noteFont);
    const QRectF exposed = QRectF(ev->rect()).adjusted(-2, -2, 2, 2);
    const TabNote* resizing = (drag_ == Drag::ResizeLeft || drag_ == Drag::ResizeRight) && moved_
                                  ? findNote(proj, dragNote_)
                                  : nullptr;
    // A right-drag shows what it will do: notes to delete fade out, notes to mute turn grey.
    bool swipeMutes = false;
    if (drag_ == Drag::Mute)
        for (const auto& id : swiped_)
            if (const TabNote* n = findNote(proj, id); n && !n->muted) swipeMutes = true;
    auto paintNote = [&](const QRectF& r, const TabNote& n, bool selected, bool ghost, bool label = true) {
        const bool swiped = swiped_.count(n.id) > 0;
        const bool muted = (drag_ == Drag::Mute && swiped) ? swipeMutes : n.muted;
        // Detected notes: confidence colour, tinted by the lane they were analysed from (lane 1+).
        QColor fill = n.source == NoteSource::Detected ? laneTint(confidenceColor(n.confidence), n.sourceLane, 0.45) : pal.edited;
        if (muted) fill = QColor(0x6b, 0x70, 0x78);  // grey: not played, not exported
        if (selected) fill = muted ? pal.accent.darker(170) : pal.accent;
        fill.setAlpha(ghost ? 90 : muted ? 150 : 215);
        const QRect box = pixelRect(r);
        if (drag_ == Drag::Erase && swiped) {
            QColor gone = pal.record;
            gone.setAlpha(60);
            drawNoteBox(p, box, gone, pal.record, 1);
            return;
        }
        drawNoteBox(p, box, fill, ghost ? pal.accent : fill.darker(170), ghost ? 2 : 1);
        if (!ghost && box.height() >= 6) {
            // Velocity: a bar along the bottom of the note, its full length at 100 %.
            QColor vc = selected ? pal.onAccent : (pal.dark ? QColor(20, 20, 20) : QColor(255, 255, 255));
            vc.setAlpha(150);
            const int h = rh >= 14 ? 2 : 1;
            const int w = std::max(1, static_cast<int>(std::lround((box.width() - 4) * std::clamp(n.velocity, 0.0, 1.0))));
            p.fillRect(QRect(box.left() + 2, box.bottom() - h - 1, w, h), vc);
        }
        if (!ghost && c_->highlightHard() && c_->isHard(n.id)) {  // rare: worth the antialiasing
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(QPen(pal.lowConfidence, 2));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(r.adjusted(-1, -1, 1, 1), 3, 3);
            p.setRenderHint(QPainter::Antialiasing, false);
        }
        if (!ghost && label && r.width() > 22 && rh >= 10) {
            // Where the tab plays it: string/fret (cached glyphs: drawText lays the text out every time).
            const QStaticText& label = fretLabel(n.position.string, n.position.fret);
            if (label.size().width() + 4 <= r.width()) {
                p.setPen(selected ? pal.onAccent : (pal.dark ? QColor(20, 20, 20) : QColor(255, 255, 255)));
                p.drawStaticText(QPointF(box.left() + 3, box.top() + (box.height() - label.size().height()) / 2.0), label);
            }
        }
    };
    for (const TabNote& n : proj.notes) {
        if (!fl::isVisible(proj, n)) continue;
        const bool selected = sel.count(n.id) > 0;
        const bool dragging = selected && drag_ == Drag::Move && moved_;
        const QRectF r = noteRect(n);
        // A moved or resized note is drawn where it goes, as it will look (FL Studio); a
        // Shift+drag copy leaves the original in place.
        if (const auto jp = junctionPreview_.find(n.id); jp != junctionPreview_.end() && drag_ == Drag::Junction) {
            // Shift+drag where notes meet: drawn where the meeting point goes.
            TabNote g = n;
            std::tie(g.startTick, g.durationTicks) = jp->second;
            const QRectF gr = noteRect(g);
            if (gr.intersects(exposed)) paintNote(gr, g, selected, false);
            continue;
        }
        const bool live = dragging || (selected && resizing);
        if ((!live || clone_) && r.intersects(exposed)) paintNote(r, n, selected && !(live && clone_), false);
        if (live) {
            TabNote g = n;
            if (dragging) {
                g.startTick = std::max<Tick>(0, n.startTick + deltaTicks_);
                g.pitch = n.pitch + deltaPitch_;
            } else {
                std::tie(g.startTick, g.durationTicks) = resizedSpan(n, *resizing, drag_ == Drag::ResizeLeft);
            }
            const QRectF gr = noteRect(g);
            // The string and fret of a new pitch are chosen on release: no label until then.
            if (gr.intersects(exposed)) paintNote(gr, g, true, false, g.pitch == n.pitch);
        }
    }
    if (drag_ == Drag::Create) {
        TabNote g;
        g.pitch = createPitch_;
        g.startTick = createStart_;
        g.durationTicks = createEnd_ - createStart_;
        g.source = NoteSource::Added;
        paintNote(noteRect(g), g, true, false, false);  // the note itself, under the mouse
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
    // While recording: the notes heard so far, red outlines on their pitch rows (they become
    // real notes when the take is transcribed). After the take they stay, faded and dashed,
    // until the transcription is done.
    const Recorder* rec = c_->recorder();
    if (rec->active() || !rec->pendingNotes().empty()) {
        const bool pending = !rec->active();
        p.save();
        p.setClipRect(QRectF(area).intersected(exposed));
        QColor fill = pal.record;
        fill.setAlpha(pending ? 40 : 70);
        p.setBrush(fill);
        p.setPen(QPen(pal.record, 1.2, pending ? Qt::DashLine : Qt::SolidLine));
        for (const LiveNote& n : pending ? rec->pendingNotes() : rec->liveNotes()) {
            const double x0 = tl_->xForTime(n.onsetS), x1 = tl_->xForTime(std::max(n.offsetS, n.onsetS + 0.05));
            if (x1 < exposed.left() || x0 > exposed.right()) continue;
            const QRectF r(x0, pitchTop(n.pitch) + 1, std::max(4.0, x1 - x0 - 1), rh - 2);
            if (!r.intersects(exposed)) continue;
            p.drawRect(r.adjusted(0.5, 0.5, -0.5, -0.5));
        }
        p.restore();
    }
    {
        p.save();
        p.setClipRect(QRectF(area).intersected(exposed));
        paintTranscribingIn(p, *c_, *tl_, QRectF(area), false);
        p.restore();
    }
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setClipRect(ev->rect());

    // Velocity lane (FL Studio's event editor): a stem per note, as tall as its velocity.
    if (const QRectF lane = laneRect(); !lane.isEmpty()) {
        p.fillRect(QRectF(0, rollBottom(), width(), height() - rollBottom()), pal.window);
        p.fillRect(lane, pal.panel);
        p.setClipRect(lane.toAlignedRect().intersected(ev->rect()));
        paintBeatGrid(p, *tl_, *c_, lane.toAlignedRect(), false);
        auto laneY = [&](double v) { return lane.bottom() - 4 - std::clamp(v, 0.0, 1.0) * (lane.height() - 10); };
        QColor guide = pal.beatLine;
        guide.setAlpha(200);
        p.setPen(QPen(guide, 1, Qt::DotLine));
        for (double g : {0.25, 0.5, 0.75, 1.0}) p.drawLine(QPointF(lane.left(), laneY(g)), QPointF(lane.right(), laneY(g)));
        // Stems and bars as plain fills, the dots from a cached antialiased picture.
        const QRectF laneExposed = lane.intersected(exposed);
        for (const TabNote& n : proj.notes) {
            if (!fl::isVisible(proj, n)) continue;
            const double x = tickX(n.startTick) + 1.5;
            const double xEnd = std::max(x + 2, tickX(n.endTick()) - 1);
            if (xEnd < laneExposed.left() - 5 || x > laneExposed.right() + 5) continue;
            const bool selected = sel.count(n.id) > 0;
            QColor c = n.muted ? QColor(0x6b, 0x70, 0x78)
                               : n.source == NoteSource::Detected ? laneTint(confidenceColor(n.confidence), n.sourceLane, 0.45)
                                                                  : pal.edited;
            if (selected) c = pal.accent;
            const double y = laneY(n.velocity);
            QColor fillUnder = c;
            fillUnder.setAlpha(selected ? 70 : 38);  // a soft bar along the note's length
            p.fillRect(QRectF(QPointF(x, y), QPointF(xEnd, lane.bottom() - 2)), fillUnder);
            const double sw = selected ? 2.0 : 1.5;
            p.fillRect(QRectF(x - sw / 2, y, sw, lane.bottom() - 2 - y), c);
            p.drawPixmap(QPointF(x - 5, y - 5), laneDot(c, selected));
        }
        p.setClipRect(ev->rect());
        p.fillRect(QRectF(0, lane.top(), tl_->leftMargin() - 1, lane.height()), pal.panel);
        p.setPen(pal.textMuted);
        p.setFont(uiFont(7));
        p.drawText(QRectF(0, lane.top(), tl_->leftMargin() - 4, lane.height()), Qt::AlignCenter, tr("Vel"));
        p.setPen(pal.border);
        p.drawLine(QPointF(tl_->leftMargin() - 1, lane.top()), QPointF(tl_->leftMargin() - 1, lane.bottom()));
    }

    // Keyboard in the gutter
    p.fillRect(QRect(0, kRuler, gutter, rollBottom() - kRuler), pal.panel);
    p.setFont(uiFont(6.5));
    for (int pitch = top; pitch >= lowPitch() && pitchTop(pitch) < rollBottom(); --pitch) {
        const QRectF key(0, pitchTop(pitch), gutter - 1, rh);
        if (key.bottom() < kRuler) continue;
        const bool black = blackKey(pitch);
        QColor keyColor = black ? QColor(35, 35, 38) : QColor(222, 222, 216);
        if (pitch == hoverPitch_) keyColor = black ? pal.accent.darker(160) : pal.accent.lighter(150);
        p.fillRect(key.adjusted(0, 0, black ? -gutter * 0.35 : 0, 0), keyColor);
        if (pitch < tuningLow && pitch != hoverPitch_) {  // keys below the tuning a little dimmer, as their rows
            QColor dim = pal.window;
            dim.setAlpha(pal.dark ? 80 : 40);
            p.fillRect(key.adjusted(0, 0, black ? -gutter * 0.35 : 0, 0), dim);
        }
        p.setPen(QColor(120, 120, 120));
        p.drawLine(QPointF(0, key.bottom()), QPointF(gutter - 1, key.bottom()));
        if ((pitch % 12 == 0 || pitch == hoverPitch_) && rh >= 8) {
            p.setPen(black ? pal.text : QColor(60, 60, 60));  // a black key's label sits beside it
            p.drawText(key.adjusted(2, 0, -3, 0), Qt::AlignVCenter | Qt::AlignRight,
                       QString::fromStdString(noteName(pitch)));
        }
    }
    if (gridBottom < rollBottom() - 1) {
        p.setPen(QPen(pal.borderStrong, 1));
        p.drawLine(QPointF(0, gridBottom), QPointF(gutter, gridBottom));
    }
    p.setPen(pal.border);
    p.drawLine(gutter - 1, kRuler, gutter - 1, rollBottom());

    // Ruler
    const QRect ruler(0, 0, width(), kRuler);
    p.fillRect(ruler, pal.panel);
    p.setClipRect(QRect(gutter, 0, width() - gutter, kRuler).intersected(ev->rect()));
    paintBeatGrid(p, *tl_, *c_, QRect(gutter, 0, width() - gutter, kRuler), true);
    // The numbered flags, as in the timeline's ruler (there they are dragged and edited).
    if (c_->durationS() > 0) paintFlags(p, *tl_, *c_, QRect(gutter, 0, width() - gutter, kRuler - 1).intersected(ev->rect()));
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
    const int gutter = static_cast<int>(tl_->leftMargin());
    if (e->button() == Qt::RightButton) {
        // FL Studio: right-click deletes, right-drag deletes everything it passes over;
        // with Shift it mutes (or unmutes) instead. Applied on release, as one undo step.
        if (pressPos_.y() < kRuler || pressPos_.y() >= rollBottom() || pressPos_.x() < gutter) return;
        drag_ = (e->modifiers() & Qt::ShiftModifier) ? Drag::Mute : Drag::Erase;
        swiped_.clear();
        lastSwipe_ = pressPos_;
        swipe(pressPos_, pressPos_);
        update();
        return;
    }
    if (e->button() != Qt::LeftButton) return;
    const bool free = e->modifiers() & Qt::AltModifier;
    const bool ctrl = e->modifiers() & Qt::ControlModifier, shift = e->modifiers() & Qt::ShiftModifier;
    if (laneRect().contains(pressPos_)) {  // draw velocities
        drag_ = Drag::Velocity;
        ++laneGesture_;
        lastSwipe_ = pressPos_;
        drawVelocities(pressPos_, pressPos_);
        return;
    }
    if (pressPos_.y() >= rollBottom()) return;  // the gap above the lane
    if (pressPos_.y() < kRuler) {
        drag_ = Drag::Seek;
        c_->seek(seekTime(pressPos_.x(), free));
        return;
    }
    const int pitch = pitchAtY(pressPos_.y());
    if (pressPos_.x() < gutter) {  // the keyboard: hear the pitch
        Instrument inst = c_->project().instrument;
        if (candidatePositions(pitch, inst).empty())
            if (const auto t = tuningReaching(inst, pitch)) inst.tuning = *t;
        const auto pos = candidatePositions(pitch, inst);
        if (!pos.empty()) c_->previewNote(pitch, pos.front());
        return;
    }
    Part part = Part::None;
    const TabNote* n = noteAt(pressPos_, &part);
    // Ctrl+drag selects with a rectangle wherever it starts (FL Studio); Ctrl+Shift adds to
    // the selection. A Ctrl+click on a note without moving toggles that note.
    if (ctrl) {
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
            // Shift+drag on the edge where two notes meet moves that point: the first note
            // ends and the next one starts there (FL Studio).
            if (const auto j = junctionAt(pressPos_)) {
                junction_ = *j;
                junctionPreview_.clear();
                drag_ = Drag::Junction;
                setCursor(Qt::SplitHCursor);
                return;
            }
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
    // Draw a new note with the last length, as in FL Studio: dragging moves it (pitch and
    // time), Shift+drag sets its length instead. Below the tuning it goes on the tuning that
    // reaches it, chosen on release.
    if (pitch < lowPitch() || pitch > highPitch()) return;
    createSizing_ = shift;
    Instrument inst = c_->project().instrument;
    createTuning_.reset();
    if (candidatePositions(pitch, inst).empty()) {
        createTuning_ = tuningReaching(inst, pitch);
        if (!createTuning_) return;
        inst.tuning = *createTuning_;
    }
    const auto pos = candidatePositions(pitch, inst);
    if (pos.empty()) return;
    c_->clearSelection();
    drag_ = Drag::Create;
    createPitch_ = pitch;
    createStart_ = snapDown(ticksAtX(pressPos_.x()), free);
    const Tick g = free ? 0 : snapTicks();
    // Shift (drawing the length): the note starts as short as it can be, one snap step, and
    // grows as the mouse drags it out, as in FL Studio. A plain click uses the last length.
    if (shift) createEnd_ = createStart_ + std::max<Tick>(g > 0 ? g : kPPQ / 32, kPPQ / 32);
    else createEnd_ = createStart_ + (lastLength_ > 0 ? lastLength_ : g > 0 ? g : kPPQ / 2);
    c_->previewNote(pitch, pos.front());
    update();
}

void PianoRollView::mouseMoveEvent(QMouseEvent* e) {
    const QPointF pos = e->position();
    const bool free = e->modifiers() & Qt::AltModifier;
    if (drag_ == Drag::None) {
        if (pos.y() >= rollBottom()) {  // the velocity lane
            setHoverPitch(-1);
            setCursor(laneRect().contains(pos) ? Qt::CrossCursor : Qt::ArrowCursor);
            if (laneRect().contains(pos))
                emit hint(c_->selection().empty()
                              ? tr("Velocity lane - drag to draw the velocities of the notes under the mouse")
                              : tr("Velocity lane - drag to draw velocities; only the selected notes change"));
            return;
        }
        Part part = Part::None;
        const TabNote* n = pos.y() >= kRuler ? noteAt(pos, &part) : nullptr;
        const bool ctrl = e->modifiers() & Qt::ControlModifier, shift = e->modifiers() & Qt::ShiftModifier;
        if (ctrl && pos.y() >= kRuler && pos.x() >= tl_->leftMargin()) setCursor(Qt::CrossCursor);
        else if (n && shift && junctionAt(pos)) setCursor(Qt::SplitHCursor);
        else if (n && shift) setCursor(Qt::DragCopyCursor);
        else if (n && (part == Part::LeftEdge || part == Part::RightEdge)) setCursor(Qt::SizeHorCursor);
        else if (n) setCursor(Qt::SizeAllCursor);
        else if (pos.x() >= tl_->leftMargin() && pos.y() >= kRuler) setCursor(Qt::CrossCursor);
        else setCursor(Qt::ArrowCursor);
        setHoverPitch(pos.y() >= kRuler ? pitchAtY(pos.y()) : -1);
        if (n && shift && junctionAt(pos)) {
            emit hint(tr("Shift+drag: move where the notes meet - the first ends and the next starts there "
                         "(Alt: no snapping)"));
        } else if (n) {
            emit hint(tr("%1 on string %2, fret %3, velocity %4 - drag to move, right-click to delete, "
                         "Shift+right-click to mute, Alt+wheel = velocity")
                          .arg(QString::fromStdString(noteName(n->pitch)))
                          .arg(n->position.string)
                          .arg(n->position.fret)
                          .arg(std::lround(n->velocity * 100)));
        } else if (pos.y() >= kRuler && pos.x() >= tl_->leftMargin()) {
            emit hint(tr("%1 - click to add a note with the last length (drag to place it, Shift+drag to set its length), Ctrl+drag to select, middle button to pan")
                          .arg(QString::fromStdString(noteName(pitchAtY(pos.y())))));
        } else if (pos.y() >= kRuler) {
            emit hint(tr("%1 - click a key to hear it").arg(QString::fromStdString(noteName(pitchAtY(pos.y())))));
        }
        return;
    }
    if ((pos - pressPos_).manhattanLength() > 3) moved_ = true;
    const Tick minLen = std::max<Tick>(free ? kPPQ / 32 : snapTicks(), kPPQ / 32);
    resizeMin_ = minLen;
    switch (drag_) {
    case Drag::Seek:
        c_->seek(seekTime(pos.x(), free));
        break;
    case Drag::Pan:
        tl_->setScroll(panScrollS_ - (pos.x() - pressPos_.x()) / tl_->pixelsPerSecond());
        scrollRow_ = panRow_ - static_cast<int>(std::lround((pos.y() - pressPos_.y()) / rowH()));
        clampScroll();
        update();
        break;
    case Drag::Create: {
        if (!moved_) break;  // a click keeps the last length where it was clicked
        if (createSizing_) {
            const Tick end = snapped(ticksAtX(pos.x()), free);
            createEnd_ = std::max(createStart_ + minLen, end);
            update();
            break;
        }
        // Move the new note with the mouse, keeping its length.
        const Tick len = createEnd_ - createStart_;
        createStart_ = std::max<Tick>(0, snapDown(ticksAtX(pos.x()), free));
        createEnd_ = createStart_ + len;
        const int target = pitchAtY(pos.y());
        if (target != createPitch_ && target >= lowPitch() && target <= highPitch()) {
            Instrument inst = c_->project().instrument;
            std::optional<Tuning> tuning;
            if (candidatePositions(target, inst).empty()) {
                tuning = tuningReaching(inst, target);
                if (tuning) inst.tuning = *tuning;
            }
            const auto cand = candidatePositions(target, inst);
            if (!cand.empty()) {
                createPitch_ = target;
                createTuning_ = tuning;
                c_->previewNote(target, cand.front());
            }
        }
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
    case Drag::Junction: {
        junctionPreview_.clear();
        if (moved_)
            for (const NoteSpan& s : junctionSpans(c_->project(), junction_, snapped(ticksAtX(pos.x()), free), minLen))
                junctionPreview_[s.id] = {s.start, s.durationTicks};
        update();
        break;
    }
    case Drag::Rubber:
        rubber_ = QRectF(pressPos_, pos).normalized();
        update();
        break;
    case Drag::Erase:
    case Drag::Mute:
        swipe(lastSwipe_, pos);
        lastSwipe_ = pos;
        update();
        break;
    case Drag::Velocity:
        drawVelocities(lastSwipe_, pos);
        lastSwipe_ = pos;
        break;
    default:
        break;
    }
}

void PianoRollView::swipe(QPointF from, QPointF to) {
    const double len = std::hypot(to.x() - from.x(), to.y() - from.y());
    const int steps = std::max(1, static_cast<int>(std::ceil(len / 3.0)));  // every 3 px: small notes are not skipped
    for (int i = 0; i <= steps; ++i) {
        const QPointF pt = from + (to - from) * (static_cast<double>(i) / steps);
        if (pt.y() < kRuler || pt.y() >= rollBottom()) continue;
        if (const TabNote* n = noteAt(pt)) swiped_.insert(n->id);
    }
}

void PianoRollView::drawVelocities(QPointF from, QPointF to) {
    const QRectF lane = laneRect();
    if (lane.isEmpty()) return;
    const Project& proj = c_->project();
    const IdSet& sel = c_->selection();
    const double x0 = std::min(from.x(), to.x()) - 3, x1 = std::max(from.x(), to.x()) + 3;
    auto velocityAt = [&](double x) {
        double y = to.y();
        if (std::abs(to.x() - from.x()) > 0.5) y = from.y() + (to.y() - from.y()) * std::clamp((x - from.x()) / (to.x() - from.x()), 0.0, 1.0);
        return std::clamp((lane.bottom() - 4 - y) / (lane.height() - 10), 0.05, 1.0);
    };
    std::map<std::string, double> edits;
    for (const TabNote& n : proj.notes) {
        if (!fl::isVisible(proj, n) || (!sel.empty() && !sel.count(n.id))) continue;
        const double x = tickX(n.startTick) + 1.5;
        if (x >= x0 && x <= x1) edits[n.id] = velocityAt(x);
    }
    if (edits.empty()) return;
    c_->edit(
        tr("Draw velocities"),
        [&](Project& p) {
            for (const auto& [id, v] : edits) setVelocity(p, {id}, v);
        },
        "lane:" + std::to_string(laneGesture_));
    emit hint(tr("Velocity %1 %").arg(std::lround(edits.rbegin()->second * 100)));
}

void PianoRollView::mouseReleaseEvent(QMouseEvent* e) {
    const Drag d = drag_;
    drag_ = Drag::None;
    switch (d) {
    case Drag::Erase:
    case Drag::Mute: {
        const IdSet ids = swiped_;
        swiped_.clear();
        if (ids.empty()) {  // a right-click (or swipe) that met no note clears the selection (FL Studio)
            if (!c_->selection().empty()) c_->clearSelection();
            update();
            break;
        }
        if (d == Drag::Erase) {
            c_->edit(ids.size() > 1 ? tr("Delete notes") : tr("Delete note"), [&](Project& p) { deleteNotes(p, ids); });
        } else {
            bool muted = false;
            c_->edit(tr("Mute notes"), [&](Project& p) { muted = toggleMuted(p, ids); });
            emit hint(muted ? tr("%n note(s) muted - grey notes are not played or exported", nullptr, static_cast<int>(ids.size()))
                            : tr("%n note(s) unmuted", nullptr, static_cast<int>(ids.size())));
        }
        break;
    }
    case Drag::Create: {
        std::string id;
        const Tick start = createStart_, len = createEnd_ - createStart_;
        const int pitch = createPitch_;
        const std::optional<Tuning> tuning = createTuning_;
        createTuning_.reset();
        const QString label = tuning ? tr("Add note (%1 tuning)").arg(QString::fromStdString(tuning->name)) : tr("Add note");
        if (c_->edit(label, [&](Project& p) {
                if (tuning) setTuning(p, *tuning);  // re-fingers the other notes, keeping their pitch
                id = addPitchNote(p, start, pitch, len);
            }) &&
            !id.empty()) {
            selectOnly(id);
            lastLength_ = len;
            if (tuning)
                emit hint(tr("That note is below the old tuning: switched to %1. Suggest Tuning & Capo (Tuning in the "
                             "project bar) ranks the tunings once more notes are in.")
                              .arg(QString::fromStdString(tuning->name)));
        }
        break;
    }
    case Drag::Pan:
        setCursor(Qt::CrossCursor);
        break;
    case Drag::Junction: {
        std::vector<NoteSpan> spans;
        for (const auto& [id, span] : junctionPreview_) spans.push_back({id, span.first, span.second});
        junctionPreview_.clear();
        setCursor(Qt::SplitHCursor);
        if (moved_ && !spans.empty())
            c_->edit(tr("Move where notes meet"), [&](Project& p) { setNoteSpans(p, spans); });
        update();
        break;
    }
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
            // Every selected note (the dragged one is always selected) gets the same change.
            // One edit and one re-fingering for the whole selection (it was one per note:
            // 14 s for a 374-note song).
            std::vector<NoteSpan> spans;
            if (const TabNote* dragged = findNote(c_->project(), dragNote_))
                for (const TabNote& n : c_->project().notes)
                    if (c_->selection().count(n.id)) {
                        const auto [s, l] = resizedSpan(n, *dragged, d == Drag::ResizeLeft);
                        if (s != n.startTick || l != n.durationTicks) spans.push_back({n.id, s, l});
                    }
            const Tick l = spanLength_;
            if (!spans.empty() &&
                c_->edit(spans.size() > 1 ? tr("Resize notes") : tr("Resize note"),
                         [&](Project& p) { setNoteSpans(p, spans); }))
                lastLength_ = l;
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
        move(0, (e->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier)) ? 12 : 1);
        return;
    case Qt::Key_Down:
        move(0, (e->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier)) ? -12 : -1);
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
    case Qt::Key_L: case Qt::Key_M: case Qt::Key_S: case Qt::Key_J: case Qt::Key_Plus: case Qt::Key_Equal: case Qt::Key_Minus:
    case Qt::Key_Period: case Qt::Key_Return: case Qt::Key_Enter: case Qt::Key_Home: case Qt::Key_End:
        // The tab editor's commands: techniques, lock, split/merge, durations, play, first/last note.
        if (ed_ && ed_->handleKey(e)) return;
        break;
    default:
        break;
    }
    QWidget::keyPressEvent(e);
}

// No menu: as in FL Studio, the right button deletes (Shift: mutes); see mousePressEvent.
void PianoRollView::contextMenuEvent(QContextMenuEvent* e) { e->accept(); }


}  // namespace fl::ui
