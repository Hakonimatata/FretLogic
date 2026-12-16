#include "gui/page_view.h"

#include <QContextMenuEvent>
#include <QFontMetricsF>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QSettings>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

#include "app/alike.h"
#include "app/editing.h"
#include "core/pitch.h"
#include "export/tab_layout.h"
#include "gui/controller.h"
#include "gui/recorder.h"
#include "gui/tab_editor.h"
#include "gui/theme.h"
#include "gui/transcribing.h"

namespace fl::ui {

namespace {
constexpr double kGap = 24.0;  // pixels between pages

// A soft shadow under a page, a little lower than it, so the page lifts off the desk: rings that
// fade out, stacked (the alpha adds up towards the edge).
void paintPageShadow(QPainter& p, const QRectF& r, bool dark) {
    constexpr int kSpread = 14;
    constexpr double kDrop = 4.0;
    const int peak = dark ? 26 : 16;  // a dark page needs more to stand out from a dark desk
    p.save();
    p.setPen(Qt::NoPen);
    for (int k = kSpread; k >= 1; --k) {
        const double t = 1.0 - static_cast<double>(k) / (kSpread + 1);
        p.setBrush(QColor(0, 0, 0, static_cast<int>(std::lround(peak * t * t))));
        p.drawRoundedRect(r.adjusted(-k, -k + kDrop, k, k + kDrop), k, k);
    }
    p.restore();
}
constexpr double kTop = 20.0;
}  // namespace

PageView::PageView(Controller* c, TabEditor* editor, QWidget* parent) : QWidget(parent), c_(c), ed_(editor) {
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setAttribute(Qt::WA_OpaquePaintEvent);
    connect(c_, &Controller::projectChanged, this, &PageView::rebuild);
    connect(c_, &Controller::selectionChanged, this, qOverload<>(&QWidget::update));
    connect(c_, &Controller::highlightChanged, this, qOverload<>(&QWidget::update));
    connect(ed_, &TabEditor::caretChanged, this, qOverload<>(&QWidget::update));
    connect(ed_, &TabEditor::alikeChanged, this, qOverload<>(&QWidget::update));
    connect(ed_, &TabEditor::positionsChanged, this, [this] {
        hoverPosition_ = -1;
        update();
    });
    // The live notes of a take being recorded: the playhead's line, about ten times a second.
    // The page grows with the take (Description.md "Runde 21": the notes piled up at the end).
    connect(c_->recorder(), &Recorder::liveUpdated, this, [this, n = 0]() mutable {
        if (followLiveTake()) return;
        if (!c_->recorder()->active()) update();  // the faded notes went
        else if (++n % 3 == 0) update(lastSysRect_.isNull() ? rect() : lastSysRect_);
    });
    connect(c_->recorder(), &Recorder::stateChanged, this, [this] {
        if (!followLiveTake()) update();
    });
    // While a take (or anything) is transcribed: a pill at the top of what you see.
    connect(c_, &Controller::analysisStarted, this, qOverload<>(&QWidget::update));
    connect(c_, &Controller::analysisFinished, this, qOverload<>(&QWidget::update));
    // Where it was drawn last is repainted too: the page scrolls under it.
    auto movePill = [this] {
        const QRect r = pillRect();
        update(r.united(lastPill_));
        lastPill_ = r;
    };
    connect(c_, &Controller::analysisProgress, this, movePill);
    connect(c_, &Controller::analysisAnimated, this, [this, movePill] {
        if (isVisible()) movePill();
    });
    connect(ed_, &TabEditor::ensureVisible, this, [this](Tick t) {
        if (isVisible()) showTick(t);
    });
    connect(c_, &Controller::positionChanged, this, [this](double s) {
        // Repaint only the line (system) the playhead is in and the one it was in: that is
        // where the playhead and the sounding notes are. A whole-page repaint on every tick
        // took 25-40 ms and kept the GUI thread busy during playback.
        const auto pos = layout_ ? layout_->position(c_->project().tempoMap.secondsToTicks(s)) : std::nullopt;
        QRect sys;
        if (pos)
            sys = QRectF(toWidget(pos->page, 0, pos->top - 12), toWidget(pos->page, TabLayout::kPageW, pos->bottom + 4))
                      .toAlignedRect()
                      .adjusted(-6, -6, 6, 6);
        if (sys.isNull() || lastSysRect_.isNull()) update();
        else update(QRegion(sys) + QRegion(lastSysRect_));
        lastSysRect_ = sys;
        if (!follow_ || !c_->isPlaying() || !layout_ || !isVisible()) return;
        if (!pos) return;
        if (pos->page != lastPlayPage_ || std::abs(pos->top - lastPlayTop_) > 0.1) {
            lastPlayPage_ = pos->page;
            lastPlayTop_ = pos->top;
            const QPointF a = toWidget(pos->page, 0, pos->top - 12);
            const QPointF b = toWidget(pos->page, TabLayout::kPageW, pos->bottom + 40);
            emit requestVisible(QRectF(a, b).toRect());
        }
    });
    rebuild();
}

PageView::~PageView() = default;

PageLayoutSettings PageLayoutSettings::load() {
    QSettings s;
    PageLayoutSettings l;
    // The PDF dialog kept the repeat choice under export/ before the page view had it.
    l.condenseRepeats = s.value("layout/condenseRepeats", s.value("export/condenseRepeats", false)).toBool();
    l.earlierSections = std::clamp(s.value("layout/earlierSections", 1).toInt(), 0, 2);
    l.barsPerRow = std::clamp(s.value("layout/barsPerRow", 0).toInt(), 0, 8);
    l.rhythm = s.value("layout/rhythm", true).toBool();
    return l;
}

void PageLayoutSettings::save() const {
    QSettings s;
    s.setValue("layout/condenseRepeats", condenseRepeats);
    s.setValue("layout/earlierSections", earlierSections);
    s.setValue("layout/barsPerRow", barsPerRow);
    s.setValue("layout/rhythm", rhythm);
}

void PageView::relayout() { rebuild(); }

QRectF PageView::noteRect(const std::string& id) const {
    const int box = noteBoxOf(id);
    return box < 0 ? QRectF() : noteRectWidget(static_cast<size_t>(box));
}

QString PageView::compactSummary() const {
    if (!layout_) return {};
    const int song = layout_->songBarCount(), printed = layout_->barCount();
    QString s = printed < song ? tr("Compact: %1 bars, %2 printed").arg(song).arg(printed)
                               : tr("Compact: no passage is played again right away");
    const int tags = static_cast<int>(layout_->alikeTags().size());
    if (tags > 0) s += tr(" - %n bar(s) almost repeat (the ≈ tags): click one to make the bars alike", nullptr, tags);
    return s;
}

void PageView::rebuild() {
    const PageLayoutSettings ls = PageLayoutSettings::load();
    LayoutOptions lo;
    lo.condenseRepeats = ls.condenseRepeats;
    lo.earlierSections = static_cast<EarlierSections>(ls.earlierSections);
    lo.alikeTags = ls.condenseRepeats;
    lo.barsPerRow = ls.barsPerRow;
    lo.rhythm = ls.rhythm;
    lo.minEndTick = liveEnd_;
    layout_ = std::make_unique<TabLayout>(c_->project(), visibleNotes(c_->project()), lo);
    hoverTag_ = -1;
    updateGeometry();
    resize(sizeHint());
    update();
}

bool PageView::followLiveTake() {
    const Recorder* r = c_->recorder();
    if (!layout_) return false;
    if (!r->active()) {
        if (liveEnd_ == 0 || !r->pendingNotes().empty()) return false;
        liveEnd_ = 0;  // the take is done (and transcribed): back to the notes' own length
        rebuild();
        return true;
    }
    // The bars reach two past the take: where the song is and the last note heard.
    const TempoMap& tm = c_->project().tempoMap;
    double endS = c_->transportPositionS();
    for (const LiveNote& n : r->liveNotes()) endS = std::max(endS, n.offsetS);
    const Tick bar = std::max<Tick>(1, tm.timeSignature().ticksPerBar());
    const Tick need = static_cast<Tick>(std::max(0.0, tm.secondsToTicks(endS)));
    if (need + bar / 2 <= layout_->endTick()) return false;
    liveEnd_ = (need / bar + 3) * bar;
    rebuild();
    return true;
}

QRect PageView::pillRect() const {
    if (!c_->analysisRunning()) return {};
    return transcribingPillRect(pillCenter()).toAlignedRect().adjusted(-3, -3, 3, 4);
}

QPointF PageView::pillCenter() const {
    const QRect vis = visibleRegion().boundingRect();
    const QRectF view = vis.isEmpty() ? QRectF(rect()) : QRectF(vis);
    return QPointF(view.center().x(), view.top() + 22);
}

double PageView::pxPerMm() const { return zoomPercent_ / 100.0 * 96.0 / 25.4; }

QSize PageView::sizeHint() const {
    const int pages = layout_ ? std::max(1, layout_->pageCount()) : 1;
    const double w = TabLayout::kPageW * pxPerMm() + 2 * kGap;
    const double h = kTop + pages * (TabLayout::kPageH * pxPerMm() + kGap);
    return QSize(static_cast<int>(w), static_cast<int>(h));
}

void PageView::setPaper(bool paper) {
    paper_ = paper;
    update();
}

void PageView::setZoom(double percent) {
    percent = std::clamp(percent, 40.0, 250.0);
    if (std::abs(percent - zoomPercent_) < 0.01) return;
    zoomPercent_ = percent;
    updateGeometry();
    resize(sizeHint());
    update();
    emit zoomChanged(zoomPercent_);
}

void PageView::fitWidth(int viewportWidth) {
    const double mm = TabLayout::kPageW;
    setZoom(std::max(40.0, (viewportWidth - 2 * kGap - 4) / mm / (96.0 / 25.4) * 100.0));
}

QRectF PageView::pageRect(int page) const {
    const double w = TabLayout::kPageW * pxPerMm(), h = TabLayout::kPageH * pxPerMm();
    const double x = std::max(kGap, (width() - w) / 2);
    return QRectF(x, kTop + page * (h + kGap), w, h);
}

QPointF PageView::toWidget(int page, double xMm, double yMm) const {
    const QRectF r = pageRect(page);
    return {r.left() + xMm * pxPerMm(), r.top() + yMm * pxPerMm()};
}

int PageView::pageAt(QPointF pos, QPointF* mm) const {
    if (!layout_) return -1;
    for (int pg = 0; pg < layout_->pageCount(); ++pg) {
        const QRectF r = pageRect(pg);
        if (r.adjusted(0, 0, 0, kGap).contains(pos)) {
            if (mm) *mm = QPointF((pos.x() - r.left()) / pxPerMm(), (pos.y() - r.top()) / pxPerMm());
            return pg;
        }
    }
    return -1;
}

QRectF PageView::noteRectWidget(size_t i) const {
    const auto& b = layout_->noteBoxes()[i];
    const QPointF c = toWidget(b.page, b.x, b.y);
    const double w = (b.w + 1.0) * pxPerMm(), h = 2.6 * pxPerMm();
    return QRectF(c.x() - w / 2, c.y() - h / 2, w, h);
}

int PageView::noteBoxOf(const std::string& id) const {
    if (!layout_ || id.empty()) return -1;
    for (size_t i = 0; i < layout_->noteBoxes().size(); ++i)
        if (layout_->notes()[layout_->noteBoxes()[i].note].id == id) return static_cast<int>(i);
    return -1;
}

std::vector<PageView::PositionBox> PageView::positionBoxes() const {
    std::vector<PositionBox> out;
    const int box = ed_->positionChoices().empty() ? -1 : noteBoxOf(ed_->positionsNote());
    const TabNote* n = box < 0 ? nullptr : findNote(c_->project(), ed_->positionsNote());
    if (!n) return out;
    const auto& b = layout_->noteBoxes()[static_cast<size_t>(box)];
    const double s = pxPerMm();
    for (const TabEditor::PositionChoice& ch : ed_->positionChoices()) {
        const QPointF c = toWidget(b.page, b.x, b.y + (ch.position.string - n->position.string) * layout_->lineSpacing());
        const double w = ((ch.position.fret >= 10 ? 2.4 : 1.4) + 1.2) * s, h = 2.7 * s;
        out.push_back({QRectF(c.x() - w / 2, c.y() - h / 2, w, h), ch.position, ch.cost, ch.easiest});
    }
    return out;
}

int PageView::positionAt(QPointF pos) const {
    const auto boxes = positionBoxes();
    for (size_t i = 0; i < boxes.size(); ++i)
        if (boxes[i].rect.adjusted(-2, -1, 2, 1).contains(pos)) return static_cast<int>(i);
    return -1;
}

void PageView::paintPositions(QPainter& p, const QColor& paper) {
    const auto boxes = positionBoxes();
    if (boxes.empty()) return;
    const Palette& pal = colors();
    const QRectF cur = noteRectWidget(static_cast<size_t>(noteBoxOf(ed_->positionsNote())));
    double y0 = cur.center().y(), y1 = y0;
    for (const PositionBox& b : boxes) {
        y0 = std::min(y0, b.rect.center().y());
        y1 = std::max(y1, b.rect.center().y());
    }
    QColor guide = pal.accent;
    guide.setAlpha(90);
    p.setPen(QPen(guide, 1.0, Qt::DashLine));
    p.drawLine(QPointF(cur.center().x(), y0), QPointF(cur.center().x(), y1));
    const double s = pxPerMm();
    QFont num = tabFont(9.5);
    num.setPixelSize(std::max(7, static_cast<int>(std::lround(2.3 * s))));
    QFont small = uiFont(7);
    small.setPixelSize(std::max(7, static_cast<int>(std::lround(1.7 * s))));
    for (size_t i = 0; i < boxes.size(); ++i) {
        const PositionBox& b = boxes[i];
        const bool hover = static_cast<int>(i) == hoverPosition_;
        p.setPen(Qt::NoPen);
        p.setBrush(paper);  // hide the staff line under it
        p.drawRoundedRect(b.rect, 3, 3);
        QColor fill = pal.accent;
        fill.setAlpha(hover ? 130 : 40);
        p.setBrush(fill);
        p.setPen(QPen(pal.accent, hover ? 1.5 : 1.0, b.easiest || hover ? Qt::SolidLine : Qt::DashLine));
        p.drawRoundedRect(b.rect, 3, 3);
        p.setFont(num);
        p.setPen(hover ? (paper_ ? QColor(0, 0, 0) : pal.text) : (paper_ ? pal.accent.darker(125) : pal.accent));
        p.drawText(b.rect, Qt::AlignCenter, QString::number(b.position.fret));
        if (b.easiest) {  // named; how much harder the others are is in their tooltip
            small.setBold(true);
            p.setFont(small);
            p.setPen(paper_ ? pal.accent.darker(125) : pal.accent);
            p.drawText(QRectF(b.rect.right() + 0.8 * s, b.rect.top(), 14 * s, b.rect.height()), Qt::AlignLeft | Qt::AlignVCenter, tr("easiest"));
        }
    }
}

const TabNote* PageView::noteAt(QPointF pos) const {
    if (!layout_) return nullptr;
    for (size_t i = 0; i < layout_->noteBoxes().size(); ++i)
        if (noteRectWidget(i).adjusted(-2, -1, 2, 1).contains(pos))
            return findNote(c_->project(), layout_->notes()[layout_->noteBoxes()[i].note].id);
    return nullptr;
}

std::optional<std::pair<Tick, int>> PageView::caretAt(QPointF pos) const {
    if (!layout_ || layout_->pageCount() == 0) return std::nullopt;
    // Clicks in the grey area beside a page count as the page's margin: left of a row
    // puts the caret at the row's start, right of it at its last position.
    const QRectF r0 = pageRect(0);
    pos.setX(std::clamp(pos.x(), r0.left() + 1.0, r0.right() - 1.0));
    QPointF mm;
    const int pg = pageAt(pos, &mm);
    if (pg < 0) return std::nullopt;
    double rowEnd = 0;
    const auto h = layout_->hit(pg, mm.x(), mm.y(), &rowEnd);
    if (!h) return std::nullopt;
    const Tick g = gridTicks(c_->project().settings.grid);
    Tick t = std::max<Tick>(0, static_cast<Tick>(std::floor(h->first / static_cast<double>(g) + 0.5)) * g);
    // The end of a row is the start of the next one: stay on the clicked row.
    if (t >= static_cast<Tick>(rowEnd) && rowEnd > g) t = static_cast<Tick>(rowEnd) - g;
    return std::make_pair(t, h->second);
}

bool PageView::playheadHit(QPointF pos) const {
    if (!layout_) return false;
    const auto p = layout_->position(c_->project().tempoMap.secondsToTicks(c_->positionS()));
    if (!p) return false;
    const QPointF a = toWidget(p->page, p->x, p->top - 4.5), b = toWidget(p->page, p->x, p->bottom + 2.0);
    return std::abs(pos.x() - a.x()) <= 5 && pos.y() >= a.y() - 4 && pos.y() <= b.y() && !noteAt(pos);
}

void PageView::showTick(Tick t) {
    if (!layout_) return;
    const auto p = layout_->position(static_cast<double>(t), ed_->caretString());
    if (!p) return;
    const QPointF a = toWidget(p->page, p->x - 15, p->top - 10), b = toWidget(p->page, p->x + 15, p->bottom + 14);
    emit requestVisible(QRectF(a, b).toRect());
}

// ------------------------------------------------------------------ painting

void PageView::paintEvent(QPaintEvent* ev) {
    const Palette& pal = colors();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    p.fillRect(rect(), paper_ ? pal.backdrop : pal.window);
    if (!layout_) return;
    const Project& proj = c_->project();

    EngraveStyle st;
    if (!paper_) {
        st.paper = pal.surface;
        st.ink = pal.text;
        st.staff = pal.staffLine;
        st.muted = pal.textMuted;
        st.faint = pal.textFaint;
    }
    const auto& sel = c_->selection();
    const double play = c_->positionS();
    const bool playing = c_->isPlaying();
    const double playTicks = layout_->printedTicks(proj.tempoMap.secondsToTicks(play));
    st.noteInk = [&](const TabNote& n) {
        if (sel.count(n.id)) return paper_ ? QColor(0, 0, 0) : pal.onAccent;
        if (n.muted) return paper_ ? QColor(180, 180, 180) : pal.textFaint;  // muted: grey, not printed
        if (n.source != NoteSource::Detected) return paper_ ? QColor(30, 90, 170) : pal.edited;
        // Notes analysed from a lane (1+) take a shade of its colour (on screen; PDF export is plain).
        if (n.confidence >= 0.85) return laneTint(st.ink, n.sourceLane, paper_ ? 0.6 : 0.55);
        const QColor c = confidenceColor(n.confidence);
        return laneTint(paper_ ? c.darker(140) : c, n.sourceLane, 0.45);
    };
    // The notes that differ between a bar and the bar it almost repeats (the tag under the mouse).
    IdSet differs;
    if (hoverTag_ >= 0 && static_cast<size_t>(hoverTag_) < layout_->alikeTags().size()) {
        const auto& tag = layout_->alikeTags()[static_cast<size_t>(hoverTag_)];
        for (size_t i : tag.differs) differs.insert(layout_->notes()[i].id);
        for (size_t i : tag.differsInLike) differs.insert(layout_->notes()[i].id);
    }
    const IdSet& alike = ed_->alikeHighlight();
    st.noteHighlight = [&](const TabNote& n) {
        if (sel.count(n.id)) return pal.accent;
        if (differs.count(n.id)) {
            QColor c = pal.midConfidence;
            c.setAlpha(paper_ ? 120 : 140);
            return c;
        }
        if (alike.count(n.id)) return pal.accentSoft;  // Highlight Alike: the same notes elsewhere
        if (c_->highlightHard() && c_->isHard(n.id)) {
            QColor warn = pal.record;  // hard to play as written
            warn.setAlpha(paper_ ? 70 : 95);
            return warn;
        }
        // In the printed bars: a later pass of a condensed repeat lights up the notes written for it.
        if ((playing || play > 0) && playTicks >= static_cast<double>(n.startTick) &&
            playTicks < static_cast<double>(n.endTick()))
            return paper_ ? QColor(255, 222, 160) : pal.playingBg;
        return QColor(0, 0, 0, 0);
    };

    for (int pg = 0; pg < layout_->pageCount(); ++pg) {
        const QRectF r = pageRect(pg);
        if (!r.adjusted(-16, -16, 16, 20).intersects(ev->rect())) continue;
        paintPageShadow(p, r, !paper_);
        p.save();
        p.translate(r.topLeft());
        p.setClipRect(QRectF(0, 0, r.width(), r.height()));
        layout_->paintPage(p, pg, pxPerMm(), st);
        p.restore();
    }

    // Compact (on screen only): "≈ 22" over a bar that almost repeats bar 22. Hover: the notes
    // that differ light up; click: make the two bars alike, so they fold.
    for (size_t t = 0; t < layout_->alikeTags().size(); ++t) {
        const QRectF r = tagRect(t);
        if (!r.intersects(ev->rect())) continue;
        const auto& tag = layout_->alikeTags()[t];
        QColor c = pal.midConfidence;
        if (paper_) c = c.darker(135);
        QColor fill = c;
        fill.setAlpha(static_cast<int>(t) == hoverTag_ ? 90 : 40);
        p.setPen(QPen(c, 1.0));
        p.setBrush(fill);
        p.drawRoundedRect(r, r.height() / 2, r.height() / 2);
        p.setFont(uiFont(7.5, true));
        p.setPen(paper_ ? c.darker(130) : c.lighter(115));
        p.drawText(r, Qt::AlignCenter, QString::fromUtf8("≈ %1").arg(tag.like + 1));
    }

    // Caret
    if (hasFocus() && sel.empty()) {
        if (const auto c = layout_->position(static_cast<double>(ed_->caretTick()), ed_->caretString())) {
            const QPointF w = toWidget(c->page, c->x, c->y);
            const double s = pxPerMm();
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(pal.accent, 1.4, Qt::DashLine));
            p.drawRoundedRect(QRectF(w.x() - 1.3 * s, w.y() - 1.4 * s, 2.6 * s, 2.8 * s), 2, 2);
            if (!ed_->digitBuffer().isEmpty()) {
                p.setPen(pal.accent);
                p.setFont(uiFont(9, true));
                p.drawText(QRectF(w.x() - 10, w.y() - 3.8 * s, 20, 2 * s), Qt::AlignCenter, ed_->digitBuffer());
            }
        }
    }
    // Where a click would put the caret (faint), so you can aim before clicking.
    if (hover_ && drag_ == Drag::None) {
        if (const auto c = layout_->position(static_cast<double>(hover_->first), hover_->second)) {
            const QPointF w = toWidget(c->page, c->x, c->y);
            const double s = pxPerMm();
            QColor faint = pal.accent;
            faint.setAlpha(110);
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(faint, 1.1, Qt::DotLine));
            p.drawRoundedRect(QRectF(w.x() - 1.3 * s, w.y() - 1.4 * s, 2.6 * s, 2.8 * s), 2, 2);
        }
    }
    // Playhead inside the current system
    if (const auto ph = layout_->position(proj.tempoMap.secondsToTicks(play))) {
        const QPointF a = toWidget(ph->page, ph->x, ph->top - 4.0), b = toWidget(ph->page, ph->x, ph->bottom + 1.5);
        p.setPen(QPen(pal.accent, drag_ == Drag::Playhead ? 2.2 : 1.6));
        p.drawLine(a, b);
        p.setPen(Qt::NoPen);
        p.setBrush(pal.accent);
        p.drawPolygon(QPolygonF({{a.x() - 5, a.y() - 4}, {a.x() + 5, a.y() - 4}, {a.x(), a.y() + 3}}));
    }
    // While recording: the notes heard so far, red outlines on their strings. After the take
    // they stay, faded and dashed, until it is transcribed.
    paintPositions(p, st.paper);
    const Recorder* rec = c_->recorder();
    if (rec->active() || !rec->pendingNotes().empty()) {
        const bool pending = !rec->active();
        const double s = pxPerMm();
        p.save();
        if (pending) p.setOpacity(0.55);
        p.setFont(uiFont(8, true));
        for (const LiveNote& n : pending ? rec->pendingNotes() : rec->liveNotes()) {
            const auto pos = layout_->position(proj.tempoMap.secondsToTicks(n.onsetS), n.position.string);
            if (!pos) continue;
            const QPointF w = toWidget(pos->page, pos->x, pos->y);
            const QRectF r(w.x() - 1.4 * s, w.y() - 1.3 * s, 2.8 * s, 2.6 * s);
            if (!r.intersects(ev->rect())) continue;
            p.setBrush(st.paper);
            p.setPen(QPen(pal.record, 1.2, pending ? Qt::DashLine : Qt::SolidLine));
            p.drawRoundedRect(r, 2, 2);
            p.setPen(pal.record);
            p.drawText(r, Qt::AlignCenter, QString::number(n.position.fret));
        }
        p.restore();
    }
    if (c_->analysisRunning() && pillRect().intersects(ev->rect()))
        paintTranscribingPill(p, pillCenter(), c_->analysisFraction(), c_->analysisPhaseS());
    if (drag_ == Drag::Rubber) {
        QColor fill = pal.accent;
        fill.setAlpha(40);
        p.setBrush(fill);
        p.setPen(QPen(pal.accent, 1));
        p.drawRect(rubber_);
    }
    if (proj.notes.empty() && !rec->active() && rec->pendingNotes().empty()) {
        p.setPen(QColor(120, 120, 120));
        p.setFont(uiFont(10));
        const QRectF r = pageRect(0);
        p.drawText(QRectF(r.left(), r.top() + 60 * pxPerMm(), r.width(), 30), Qt::AlignCenter,
                   tr("Empty page - click on a staff line and type fret numbers, draw notes in the Piano Roll, or analyze a recording."));
    }
}

// ------------------------------------------------------------------ mouse & keys

QRectF PageView::tagRect(size_t tag) const {
    const auto& t = layout_->alikeTags()[tag];
    const QPointF anchor = toWidget(t.page, t.x, t.y);
    const QFontMetricsF fm(uiFont(7.5, true));
    const double w = fm.horizontalAdvance(QString::fromUtf8("≈ %1").arg(t.like + 1)) + 12, h = fm.height() + 2;
    return QRectF(anchor.x() - w, anchor.y() - h / 2, w, h);
}

int PageView::tagAt(QPointF pos) const {
    if (!layout_) return -1;
    for (size_t t = 0; t < layout_->alikeTags().size(); ++t)
        if (tagRect(t).adjusted(-2, -2, 2, 2).contains(pos)) return static_cast<int>(t);
    return -1;
}

void PageView::showTagMenu(size_t tag, QPoint globalPos) {
    const auto t = layout_->alikeTags()[tag];  // a copy: the edit rebuilds the layout
    const int bar = t.bar, like = t.like;
    QMenu m(this);
    const QString what = t.count == 0 ? tr("only a technique or a note value differs")
                                      : tr("%n note(s) differ", nullptr, t.count);
    m.addSection(tr("Bar %1 almost repeats bar %2: %3").arg(bar + 1).arg(like + 1).arg(what));
    auto make = [this](int source, int target) {
        if (c_->edit(tr("Make bar %1 like bar %2").arg(target + 1).arg(source + 1),
                     [&](Project& p) { makeBarLike(p, source, target); }))
            emit hint(tr("Bar %1 is now like bar %2 - Ctrl+Z puts it back").arg(target + 1).arg(source + 1));
    };
    m.addAction(tr("Make Bar %1 Like Bar %2").arg(bar + 1).arg(like + 1), this, [make, bar, like] { make(like, bar); });
    m.addAction(tr("Make Bar %1 Like Bar %2").arg(like + 1).arg(bar + 1), this, [make, bar, like] { make(bar, like); });
    m.exec(globalPos);
}

void PageView::mousePressEvent(QMouseEvent* e) {
    setFocus();
    if (e->button() != Qt::LeftButton) return;
    if (const int t = tagAt(e->position()); t >= 0) {
        showTagMenu(static_cast<size_t>(t), e->globalPosition().toPoint());
        return;
    }
    pressPos_ = e->position();
    const bool ctrl = e->modifiers() & Qt::ControlModifier, shift = e->modifiers() & Qt::ShiftModifier;
    if (const int i = positionAt(pressPos_); i >= 0) {  // a shown position: the note moves there
        ed_->choosePosition(positionBoxes()[static_cast<size_t>(i)].position);
        return;
    }
    if (playheadHit(pressPos_)) {
        drag_ = Drag::Playhead;
        return;
    }
    toggleNote_.clear();
    rubberBase_ = (ctrl || shift) ? c_->selection() : IdSet{};
    const TabNote* n = noteAt(pressPos_);
    if (n && !ctrl) {
        ed_->selectNote(n->id, shift, false);
        drag_ = Drag::None;
        return;
    }
    // Empty space, or Ctrl on a note: a rectangle selects (Ctrl/Shift add); a Ctrl+click
    // without dragging toggles the note.
    if (n) {
        toggleNote_ = n->id;
    } else {
        if (!ctrl && !shift) c_->clearSelection();
        if (const auto c = caretAt(pressPos_)) ed_->setCaret(c->first, c->second);
    }
    drag_ = Drag::Rubber;
    rubber_ = QRectF(pressPos_, pressPos_);
    update();
}

void PageView::mouseMoveEvent(QMouseEvent* e) {
    if (drag_ == Drag::None) {
        if (const int t = tagAt(e->position()); t >= 0 || hoverTag_ >= 0) {
            if (t != hoverTag_) {
                hoverTag_ = t;
                update();
            }
            if (t >= 0) {
                const auto& tag = layout_->alikeTags()[static_cast<size_t>(t)];
                setCursor(Qt::PointingHandCursor);
                setToolTip(tr("Bar %1 almost repeats bar %2 (the notes that differ light up).\n"
                              "Click to make them alike, so Compact can fold them.")
                               .arg(tag.bar + 1)
                               .arg(tag.like + 1));
                return;
            }
        }
        if (const int i = positionAt(e->position()); i >= 0 || hoverPosition_ >= 0) {
            if (i != hoverPosition_) {
                hoverPosition_ = i;
                update();
            }
            if (i >= 0) {
                const PositionBox b = positionBoxes()[static_cast<size_t>(i)];
                setCursor(Qt::PointingHandCursor);
                setToolTip(tr("String %1, fret %2 - %3. Click to move the note here.")
                               .arg(b.position.string)
                               .arg(b.position.fret)
                               .arg(b.easiest ? tr("the easiest for this passage")
                                              : tr("a little harder for this passage (+%1)").arg(b.cost, 0, 'f', 1)));
                return;
            }
        }
        const TabNote* n = noteAt(e->position());
        setCursor(n ? Qt::PointingHandCursor : playheadHit(e->position()) ? Qt::SizeHorCursor : Qt::IBeamCursor);
        if (n)
            setToolTip(QString("%1 - string %2 fret %3 - confidence %4 %")
                           .arg(QString::fromStdString(noteName(n->pitch)))
                           .arg(n->position.string)
                           .arg(n->position.fret)
                           .arg(std::lround(n->confidence * 100)) +
                       c_->difficultyText(n->id));
        else
            setToolTip({});
        const auto h = n ? std::nullopt : caretAt(e->position());
        if (h != hover_) {
            hover_ = h;
            update();
        }
        return;
    }
    if (drag_ == Drag::Playhead) {
        QPointF mm;
        const int pg = pageAt(e->position(), &mm);
        if (pg >= 0)
            if (const auto h = layout_->hit(pg, mm.x(), mm.y()))
                c_->seek(std::max(0.0, c_->project().tempoMap.ticksToSeconds(h->first)));
        return;
    }
    rubber_ = QRectF(pressPos_, e->position()).normalized();
    if (rubber_.width() > 3 || rubber_.height() > 3) {
        IdSet ids = rubberBase_;
        for (size_t i = 0; i < layout_->noteBoxes().size(); ++i)
            if (rubber_.intersects(noteRectWidget(i))) ids.insert(layout_->notes()[layout_->noteBoxes()[i].note].id);
        c_->select(ids, ids.empty() ? std::string() : *ids.begin());
    }
    update();
}

void PageView::mouseReleaseEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton) return;
    if (drag_ == Drag::Rubber && rubber_.width() <= 3 && rubber_.height() <= 3) {
        if (!toggleNote_.empty()) {
            ed_->selectNote(toggleNote_, false, true);  // Ctrl+click toggles the note
        } else if (!c_->isPlaying()) {
            if (const auto c = caretAt(pressPos_))
                c_->seek(c_->project().tempoMap.ticksToSeconds(static_cast<double>(c->first)));
        }
    }
    toggleNote_.clear();
    drag_ = Drag::None;
    update();
}

void PageView::mouseDoubleClickEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton || noteAt(e->position())) return;
    if (const auto c = caretAt(e->position())) ed_->addNoteAt(c->first, c->second);
    drag_ = Drag::None;
}

void PageView::keyPressEvent(QKeyEvent* e) {
    if (!ed_->handleKey(e)) QWidget::keyPressEvent(e);
}

void PageView::contextMenuEvent(QContextMenuEvent* e) {
    const TabNote* hit = noteAt(e->pos());
    if (hit && !c_->selection().count(hit->id)) ed_->selectNote(hit->id, false, false);
    if (!hit)
        if (const auto c = caretAt(e->pos())) ed_->setCaret(c->first, c->second);
    QMenu m(this);
    ed_->fillContextMenu(m, hit);
    m.exec(e->globalPos());
}

void PageView::wheelEvent(QWheelEvent* e) {
    if (ed_->velocityWheel(noteAt(e->position()), e)) {
        endAltWheel(this, e);
        e->accept();
        return;
    }
    if (e->modifiers() & Qt::ControlModifier) {
        setZoom(zoomPercent_ * std::pow(1.0012, e->angleDelta().y()));
        e->accept();
        return;
    }
    e->ignore();  // let the scroll area scroll
}

void PageView::focusInEvent(QFocusEvent*) { update(); }
void PageView::leaveEvent(QEvent*) {
    if (hoverTag_ >= 0) {
        hoverTag_ = -1;
        update();
    }
    if (hover_) {
        hover_.reset();
        update();
    }
}
void PageView::focusOutEvent(QFocusEvent*) {
    ed_->clearDigits();
    update();
}

}  // namespace fl::ui
