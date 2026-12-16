#include "gui/waveform_view.h"

#include <QContextMenuEvent>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLineEdit>
#include <QLabel>
#include <QSlider>
#include <QWidgetAction>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>
#include <QVariantAnimation>
#include <algorithm>
#include <cmath>

#include "app/clips.h"
#include "app/flags.h"
#include "gui/controller.h"
#include "gui/icons.h"
#include "gui/motion.h"
#include "gui/recorder.h"
#include "gui/theme.h"
#include "gui/timeline.h"
#include "gui/transcribing.h"
#include "app/warp.h"
#include "core/warp.h"

namespace fl::ui {

namespace {
constexpr double kThinRow = 12.0;  // the "+" bar shown under the lanes while a clip is dragged
}  // namespace

namespace {
constexpr int kRulerH = 22;
constexpr double kEdgePx = 5.0;  // grab zone for trimming at a clip edge

QString timeLabel(double s) {
    const int m = static_cast<int>(s) / 60;
    const double sec = s - m * 60;
    return QString("%1:%2").arg(m).arg(sec, 4, 'f', 1, QChar('0'));
}
}  // namespace

QRectF flagTag(const Flag& f, double x, double top) {
    const QFontMetricsF fm(uiFont(7.5, true));
    const QString text = flagLabel(f);
    return QRectF(x, top, std::max(13.0, fm.horizontalAdvance(text) + 7.0), 11);
}

QString flagLabel(const Flag& f) {
    QString text = QString::number(f.number);
    if (!f.name.empty()) text += QStringLiteral(" ") + QString::fromStdString(f.name);
    return text;
}

void paintFlags(QPainter& p, const TimelineModel& tl, const Controller& c, const QRect& ruler,
                std::optional<std::pair<int, double>> dragged) {
    const Palette& pal = colors();
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setClipRect(ruler);
    p.setFont(uiFont(7.5, true));
    for (Flag f : allFlags(c.project())) {
        if (dragged && dragged->first == f.number) f.timeS = dragged->second;
        const double x = tl.xForTime(f.timeS);
        if (x < ruler.left() - 120 || x > ruler.right()) continue;
        // A tag with the number (and the name) over the bar numbers, on a line down the ruler.
        p.setPen(QPen(pal.info, 1.5));
        p.drawLine(QPointF(x, ruler.top() + 1), QPointF(x, ruler.bottom()));
        const QRectF tag = flagTag(f, x, ruler.top() + 1);
        p.setPen(Qt::NoPen);
        p.setBrush(pal.info);
        p.drawRoundedRect(tag, 2, 2);
        p.setPen(pal.dark ? QColor(20, 20, 20) : QColor(255, 255, 255));
        p.drawText(tag, Qt::AlignCenter, flagLabel(f));
    }
    p.restore();
}

void paintBeatGrid(QPainter& p, const TimelineModel& tl, const Controller& c, const QRect& area, bool labels) {
    const Palette& pal = colors();
    const TempoMap& tm = c.project().tempoMap;
    const TimeSignature ts = tm.timeSignature();
    const double t0 = tl.timeForX(area.left()), t1 = tl.timeForX(area.right());
    const Tick beat = ts.ticksPerBeat(), bar = ts.ticksPerBar();
    const double pxPerBeat = (tm.ticksToSeconds(static_cast<double>(beat)) - tm.ticksToSeconds(0)) * tl.pixelsPerSecond();
    Tick start = static_cast<Tick>(std::floor(tm.secondsToTicks(std::max(0.0, t0)) / static_cast<double>(beat))) * beat;
    start = std::max<Tick>(start, 0);
    const int barStride = pxPerBeat * ts.numerator < 28 ? 4 : 1;
    p.setFont(uiFont(7.5));
    for (Tick t = start;; t += beat) {
        const double s = tm.ticksToSeconds(static_cast<double>(t));
        if (s > t1) break;
        const double x = tl.xForTime(s);
        const bool isBar = t % bar == 0;
        const int barIndex = static_cast<int>(t / bar);
        if (!isBar && pxPerBeat < 6) continue;
        if (isBar && barIndex % barStride != 0 && pxPerBeat * ts.numerator < 28) continue;
        p.setPen(QPen(isBar ? pal.barLine : pal.beatLine, 1));
        if (isBar) p.setPen(QPen(QColor(pal.barLine.red(), pal.barLine.green(), pal.barLine.blue(), 110), 1));
        p.drawLine(QPointF(x, area.top()), QPointF(x, area.bottom()));
        if (labels && isBar) {
            p.setPen(pal.textMuted);
            p.drawText(QPointF(x + 3, area.top() + 10), QString::number(barIndex + 1));
        }
    }
}

WaveformView::WaveformView(Controller* controller, TimelineModel* timeline, QWidget* parent)
    : QWidget(parent), c_(controller), tl_(timeline) {
    setMouseTracking(true);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setFocusPolicy(Qt::ClickFocus);
    connect(tl_, &TimelineModel::changed, this, qOverload<>(&QWidget::update));
    connect(c_, &Controller::audioChanged, this, qOverload<>(&QWidget::update));
    connect(c_, &Controller::clipSelectionChanged, this, qOverload<>(&QWidget::update));
    connect(c_, &Controller::projectChanged, this, qOverload<>(&QWidget::update));
    connect(c_, &Controller::playbackSettingsChanged, this, qOverload<>(&QWidget::update));
    connect(c_, &Controller::busyChanged, this, qOverload<>(&QWidget::update));
    connect(c_->recorder(), &Recorder::armChanged, this, &WaveformView::updateExtraRow);
    connect(c_->recorder(), &Recorder::stateChanged, this, &WaveformView::updateExtraRow);
    connect(c_, &Controller::audioChanged, this, &WaveformView::updateExtraRow);
    connect(c_, &Controller::projectChanged, this, &WaveformView::updateExtraRow);
    lastLaneCount_ = c_->laneCount();
    extraT_ = extraTarget_ = recordsNewLane() ? 2.0 : 0.0;
    followTranscribing(
        this, c_, tl_, [this] { return QRectF(tl_->leftMargin(), kRulerH, width() - tl_->leftMargin(), height() - kRulerH); },
        true);
    connect(c_->recorder(), &Recorder::liveUpdated, this, [this] {
        // Only the growing take (and where it was last time) is repainted, 30 times a second.
        const QRect now = liveTakeRect();
        update(now.united(lastLiveRect_));
        lastLiveRect_ = now;
    });
    connect(c_, &Controller::positionChanged, this, [this](double s) {
        const double x = tl_->xForTime(s);
        if (std::abs(x - lastPlayheadX_) >= 1.0) {
            // Cover the whole playhead marker (triangle is ±5 px) plus antialiasing.
            const int a = static_cast<int>(std::floor(std::min(x, lastPlayheadX_))) - 7;
            const int b = static_cast<int>(std::ceil(std::max(x, lastPlayheadX_))) + 8;
            update(QRect(a, 0, b - a, height()));
            lastPlayheadX_ = x;
        }
    });
}

void WaveformView::resizeEvent(QResizeEvent*) { tl_->setViewWidth(width()); }

QSize WaveformView::minimumSizeHint() const {
    return {200, std::max(90, kRulerH + std::min(5, c_->laneCount()) * 24 + 4)};
}

int WaveformView::lanesShown() const { return c_->laneCount() + (extraRowH() > 0.5 ? 1 : 0); }

double WaveformView::extraRowH() const {
    const double full = static_cast<double>(height() - kRulerH) / (std::max(1, c_->laneCount()) + 1);
    const double thin = std::min(kThinRow, full);
    return extraT_ <= 1.0 ? extraT_ * thin : thin + (extraT_ - 1.0) * (full - thin);
}

double WaveformView::rowHeight(int lane) const { return lane >= c_->laneCount() ? extraRowH() : laneHeight(); }

void WaveformView::updateExtraRow() {
    const int lanes = c_->laneCount();
    const bool laneAdded = lanes > lastLaneCount_;
    if (lanes != lastLaneCount_) updateGeometry();  // the minimum height follows the lanes
    lastLaneCount_ = lanes;
    const double target = recordsNewLane() ? 2.0 : clipDrag_ == ClipDrag::Move && clipMoved_ ? (overNewRow_ ? 2.0 : 1.0) : 0.0;
    if (laneAdded && target == 0.0 && extraT_ > 1.5) {
        // The full extra row has just become a real lane: same layout, so no animation.
        if (extraAnim_) extraAnim_->stop();
        extraT_ = extraTarget_ = 0.0;
        update();
        return;
    }
    if (target == extraTarget_) {
        update();
        return;
    }
    extraTarget_ = target;
    const int ms = motion::duration(target > extraT_ ? 190 : 150);
    if (ms <= 0) {
        extraT_ = target;
        update();
        return;
    }
    if (!extraAnim_) {
        extraAnim_ = new QVariantAnimation(this);
        extraAnim_->setEasingCurve(QEasingCurve::OutCubic);
        connect(extraAnim_, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
            extraT_ = v.toDouble();
            update();
        });
    }
    extraAnim_->stop();
    extraAnim_->setDuration(ms);
    extraAnim_->setStartValue(extraT_);
    extraAnim_->setEndValue(target);
    extraAnim_->start();
}

bool WaveformView::recordsNewLane() const {
    // An armed new lane, or a take going to one: shown as an extra row under the lanes.
    const Recorder* r = c_->recorder();
    return r->active() ? r->liveLane() >= c_->laneCount() : r->armedLane() >= c_->laneCount();
}

QPointF WaveformView::armCenter(int lane) const {
    const double top = laneTop(lane), h = rowHeight(lane);
    const double left = tl_->leftMargin();
    return h >= 34 ? QPointF(left / 2.0 + 9.0, top + h - 9.0) : QPointF(left - 8.0, top + h / 2.0);
}

QPointF WaveformView::muteCenter(int lane) const {
    const double top = laneTop(lane), h = rowHeight(lane);
    const double left = tl_->leftMargin();
    return h >= 34 ? QPointF(left / 2.0 - 9.0, top + h - 9.0) : QPointF(9.0, top + h / 2.0);
}

int WaveformView::muteSwitchAt(QPointF pos) const {
    if (pos.x() >= tl_->leftMargin() || pos.y() < kRulerH) return -1;
    const int lane = laneAt(pos.y());
    if (lane < 0 || lane >= c_->laneCount() || rowHeight(lane) < 20) return -1;
    return QLineF(pos, muteCenter(lane)).length() <= 7.0 ? lane : -1;
}

double WaveformView::laneHeight() const {
    return std::max(24.0, (height() - kRulerH - extraRowH()) / std::max(1, c_->laneCount()));
}

double WaveformView::laneTop(int lane) const { return kRulerH + lane * laneHeight(); }

int WaveformView::laneAt(double y) const {
    const int lanes = c_->laneCount();
    if (extraRowH() > 0.5 && y >= laneTop(lanes)) return lanes;
    return std::clamp(static_cast<int>(std::floor((y - kRulerH) / laneHeight())), 0, std::max(0, lanes - 1));
}

QRectF WaveformView::clipRect(const AudioClip& c) const {
    const double x0 = tl_->xForTime(c.startS), x1 = tl_->xForTime(c.endS());
    return QRectF(x0, laneTop(c.lane) + 1, std::max(2.0, x1 - x0), std::max(2.0, rowHeight(c.lane) - 2));
}

WaveformView::Hit WaveformView::hitTest(QPointF pos) const {
    Hit h;
    if (pos.y() < kRulerH || pos.x() < tl_->leftMargin()) return h;
    const int lane = laneAt(pos.y());
    std::optional<AudioClip> best;
    for (const AudioClip& c : c_->clips()) {
        if (c.lane != lane) continue;
        const QRectF r = clipRect(c);
        if (pos.x() >= r.left() - kEdgePx && pos.x() <= r.right() + kEdgePx) best = c;  // later = on top
    }
    if (!best) return h;
    const QRectF r = clipRect(*best);
    h.clip = best;
    const bool wide = r.width() > 4 * kEdgePx;
    if (wide && std::abs(pos.x() - r.left()) <= kEdgePx) h.part = Part::LeftEdge;
    else if (wide && std::abs(pos.x() - r.right()) <= kEdgePx) h.part = Part::RightEdge;
    else if (pos.x() < r.left() || pos.x() > r.right()) h.clip.reset();
    else if (pos.y() < r.top() + (laneHeight() >= 40 ? 14 : 10)) h.part = Part::Header;
    else h.part = Part::Body;
    return h;
}

void WaveformView::paintClip(QPainter& p, const AudioClip& c, const QRect& dirty, float norm, bool dragged) {
    const Palette& pal = colors();
    const QRectF r = clipRect(c);
    if (r.right() < tl_->leftMargin() || r.left() > width()) return;
    const bool selected = c.id == c_->selectedClip();
    const double headerH = r.height() >= 38 ? 14 : 10;
    const LaneSettings lane = c_->laneSettings(c.lane);
    const bool muted = c.muted || lane.muted;
    // Body
    QColor body = pal.panel;
    if (dragged) body.setAlpha(200);
    p.setPen(QPen(selected ? pal.accent : pal.border, selected ? 1.5 : 1));
    p.setBrush(body);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.drawRoundedRect(r.adjusted(0.5, 0.5, -0.5, -0.5), 3, 3);
    p.setRenderHint(QPainter::Antialiasing, false);
    // Header strip with the clip's name, in the lane's colour (the recording: amber, takes: blue)
    QColor head = muted ? pal.textFaint : c.lane >= 1 ? laneColor(c.lane) : (c.take.empty() ? pal.accent : pal.info);
    head.setAlpha(selected ? 150 : 80);
    const QRectF hr(r.left() + 1, r.top() + 1, r.width() - 2, headerH);
    p.fillRect(hr, head);
    if (r.width() > 40) {
        p.setPen(selected ? pal.onAccent : pal.text);
        p.setFont(uiFont(7.0, true));
        QString name = c_->clipName(c);
        if (c.muted) name += tr("  (muted)");
        else if (lane.muted) name += tr("  (lane muted)");
        if (lane.reference) name += tr("  · reference");
        if (std::abs(c.gain - 1.0) > 1e-3)
            name += QString("  %1%2 dB").arg(c.gain > 1.0 ? "+" : "").arg(20.0 * std::log10(std::max(1e-4, c.gain)), 0, 'f', 1);
        p.drawText(hr.adjusted(4, 0, -2, 0), Qt::AlignVCenter | Qt::AlignLeft,
                   p.fontMetrics().elidedText(name, Qt::ElideRight, static_cast<int>(hr.width() - 6)));
    }
    // Waveform of the clip's part of its source
    const WaveformPeaks* peaks = c_->sourcePeaks(c.take);
    const double top = r.top() + headerH + 1, bottom = r.bottom() - 1;
    if (!peaks || bottom - top < 4) return;
    const int xa = std::max({static_cast<int>(std::ceil(r.left())), static_cast<int>(tl_->leftMargin()), dirty.left() - 1});
    const int xb = std::min({static_cast<int>(std::floor(r.right())), width() - 1, dirty.right() + 1});
    if (xb <= xa) return;
    const int n = xb - xa + 1;
    std::vector<float> mins, maxs;
    if (c.warp.empty()) {
        const double srcT0 = c.sourceStartS + (tl_->timeForX(xa) - c.startS);
        peaks->columns(srcT0, 1.0 / tl_->pixelsPerSecond(), n, mins, maxs);
    } else {
        // Warped (core/warp.h): each straight piece of the map reads its audio at its own pace.
        mins.assign(static_cast<size_t>(n), 0.f);
        maxs.assign(static_cast<size_t>(n), 0.f);
        std::vector<float> mi, ma;
        for (const WarpSegment& seg : warpSegments(c)) {
            const int sa = std::max(xa, static_cast<int>(std::ceil(tl_->xForTime(c.startS + seg.timeFrom))));
            const int sb = std::min(xb, static_cast<int>(std::ceil(tl_->xForTime(c.startS + seg.timeTo))) - 1);
            if (sb < sa) continue;
            const double t = tl_->timeForX(sa) - c.startS;
            const double src = c.sourceStartS + seg.srcFrom + (t - seg.timeFrom) * seg.speed();
            peaks->columns(src, seg.speed() / tl_->pixelsPerSecond(), sb - sa + 1, mi, ma);
            for (int i = 0; i <= sb - sa && i < static_cast<int>(mi.size()); ++i) {
                mins[static_cast<size_t>(sa - xa + i)] = mi[static_cast<size_t>(i)];
                maxs[static_cast<size_t>(sa - xa + i)] = ma[static_cast<size_t>(i)];
            }
        }
    }
    const double mid = 0.5 * (top + bottom), half = 0.46 * (bottom - top);
    const int playX = static_cast<int>(tl_->xForTime(c_->positionS()));
    const float g = norm * static_cast<float>(c.gain * lane.gain);
    // Reference lanes draw in their lane colour, a little dimmer: heard, not transcribed.
    QColor played = pal.waveform, ahead = pal.waveformDim;
    if (lane.reference) {
        played = laneTint(pal.waveform, std::max(1, c.lane), 0.6);
        ahead = laneTint(pal.waveformDim, std::max(1, c.lane), 0.45);
        ahead.setAlpha(170);
    }
    for (int i = 0; i < n; ++i) {
        const int x = xa + i;
        const double y0 = mid - std::clamp(maxs[static_cast<size_t>(i)] * g, -1.f, 1.f) * half;
        const double y1 = mid - std::clamp(mins[static_cast<size_t>(i)] * g, -1.f, 1.f) * half;
        p.setPen(muted ? pal.textFaint : (x < playX ? played : ahead));
        p.drawLine(QPointF(x + 0.5, y0), QPointF(x + 0.5, std::max(y1, y0 + 1)));
    }
    paintWarpMarkers(p, c, r, top, dragged);
}

void WaveformView::paintWarpMarkers(QPainter& p, const AudioClip& c, const QRectF& r, double bodyTop, bool dragged) {
    if (c.warp.empty()) return;
    const Palette& pal = colors();
    const bool active = dragged && clipDrag_ == ClipDrag::Warp;
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    for (size_t i = 0; i < c.warp.size(); ++i) {
        const WarpMarker& m = c.warp[i];
        if (m.timeS >= c.lengthS) break;  // past the clip's end: kept for the map, not shown
        const double x = std::round(tl_->xForTime(c.startS + m.timeS)) + 0.5;
        if (x < tl_->leftMargin() || x > width()) continue;
        const bool held = active && static_cast<int>(i) == warpIndex_;
        const bool hot = held || (c.id == hoverWarp_.first && static_cast<int>(i) == hoverWarp_.second);
        QColor line = pal.accent;
        line.setAlpha(held ? 255 : hot ? 220 : 150);
        p.setPen(QPen(line, held ? 1.6 : 1.1));
        p.drawLine(QPointF(x, bodyTop), QPointF(x, r.bottom() - 1));
        // The handle: a small flag hanging from the header.
        p.setPen(Qt::NoPen);
        p.setBrush(line);
        const double w = hot ? 5.0 : 4.0;
        p.drawPolygon(QPolygonF({{x - w, bodyTop}, {x + w, bodyTop}, {x, bodyTop + 1.6 * w}}));
    }
    if (active && warpIndex_ >= 0 && warpIndex_ < static_cast<int>(c.warp.size())) {
        // While dragging: how fast the audio on each side plays now.
        const std::vector<WarpSegment> segs = warpSegments(c);
        const double tx = c.warp[static_cast<size_t>(warpIndex_)].timeS;
        const WarpSegment* left = nullptr;
        const WarpSegment* right = nullptr;
        for (const WarpSegment& s : segs) {
            if (std::abs(s.timeTo - tx) < 1e-9) left = &s;
            if (std::abs(s.timeFrom - tx) < 1e-9) right = &s;
        }
        const double x = tl_->xForTime(c.startS + tx);
        p.setFont(uiFont(7.0, true));
        auto pill = [&](const WarpSegment* s, bool onLeft) {
            if (!s) return;
            const QString text = QString("%1 %").arg(std::lround(100.0 * s->speed()));
            const double tw = p.fontMetrics().horizontalAdvance(text) + 8;
            const QRectF box(onLeft ? x - tw - 6 : x + 6, r.bottom() - 16, tw, 13);
            p.setPen(Qt::NoPen);
            p.setBrush(pal.raised);
            p.drawRoundedRect(box, 3, 3);
            p.setPen(pal.text);
            p.drawText(box, Qt::AlignCenter, text);
        };
        pill(left, true);
        pill(right, false);
    }
    p.restore();
}

int WaveformView::warpMarkerAt(const AudioClip& c, QPointF pos) const {
    const QRectF r = clipRect(c);
    if (pos.y() < r.top() || pos.y() > r.bottom()) return -1;
    int best = -1;
    double bestD = 6.0;
    for (size_t i = 0; i < c.warp.size() && c.warp[i].timeS < c.lengthS; ++i) {
        const double d = std::abs(tl_->xForTime(c.startS + c.warp[i].timeS) - pos.x());
        if (d < bestD) {
            bestD = d;
            best = static_cast<int>(i);
        }
    }
    return best;
}

void WaveformView::mouseDoubleClickEvent(QMouseEvent* e) {
    // A double-click in a clip's audio: a warp marker there, or (on a marker) away with it.
    if (e->button() != Qt::LeftButton || c_->recorder()->active()) return;
    const Hit h = hitTest(e->position());
    if (!h.clip || h.part != Part::Body) return QWidget::mouseDoubleClickEvent(e);
    scrubbing_ = false;
    if (const int i = warpMarkerAt(*h.clip, e->position()); i >= 0) c_->removeWarpMarker(h.clip->id, i);
    else c_->addWarpMarker(h.clip->id, tl_->timeForX(e->position().x()));
}

QRect WaveformView::liveTakeRect() const {
    const Recorder* r = c_->recorder();
    if (!r->active()) return {};
    const double x0 = tl_->xForTime(r->takeStartS());
    const double x1 = tl_->xForTime(r->takeStartS() + r->takeLengthS());
    const double top = laneTop(r->liveLane());
    // The header is wide enough to read ("Count-in…") before the take has any length.
    return QRectF(x0, top + 1, std::max(x1 - x0, 76.0), rowHeight(r->liveLane()) - 2).toAlignedRect().adjusted(-2, -1, 2, 1);
}

void WaveformView::paintLiveTake(QPainter& p, const QRect& dirty) {
    const Recorder* r = c_->recorder();
    if (!r->active()) return;
    const Palette& pal = colors();
    const double x0 = tl_->xForTime(r->takeStartS());
    const double len = r->takeLengthS();
    const double x1 = tl_->xForTime(r->takeStartS() + len);
    const double top = laneTop(r->liveLane()) + 1, h = rowHeight(r->liveLane()) - 2;
    const double headerH = h >= 38 ? 14 : 10;
    const bool counting = r->state() == Recorder::State::CountIn || (len <= 0.0 && r->pass() == 0);
    const QRectF body(x0, top, std::max(2.0, x1 - x0), h);
    p.save();
    QColor fill = pal.record;
    fill.setAlpha(26);
    if (!counting) {
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(QPen(pal.record, 1.2));
        p.setBrush(fill);
        p.drawRoundedRect(body.adjusted(0.5, 0.5, -0.5, -0.5), 3, 3);
        p.setRenderHint(QPainter::Antialiasing, false);
    }
    QColor head = pal.record;
    head.setAlpha(counting ? 90 : 170);
    const QRectF hr(x0 + 1, top + 1, std::max(74.0, body.width() - 2), headerH);
    p.fillRect(hr, head);
    p.setPen(pal.text);
    p.setFont(uiFont(7.0, true));
    p.drawText(hr.adjusted(4, 0, -2, 0), Qt::AlignVCenter | Qt::AlignLeft,
               counting               ? tr("Count-in…")
               : r->loopPassS() > 0.0 ? tr("Pass %1  %2 s").arg(r->pass() + 1).arg(len, 0, 'f', 1)
                                      : tr("Recording  %1 s").arg(len, 0, 'f', 1));
    // The waveform so far: the min and max of the blocks under each pixel column.
    const auto& mins = r->liveMins();
    const auto& maxs = r->liveMaxs();
    const size_t first = r->liveFirstBlock();
    const double wTop = top + headerH + 1, wBottom = top + h - 1;
    if (!counting && first < mins.size() && wBottom - wTop >= 4) {
        const double mid = 0.5 * (wTop + wBottom), half = 0.46 * (wBottom - wTop);
        const double blocksPerPx = 1.0 / (tl_->pixelsPerSecond() * r->blockS());
        const int xa = std::max({static_cast<int>(std::ceil(x0)), static_cast<int>(tl_->leftMargin()), dirty.left() - 1});
        const int xb = std::min({static_cast<int>(std::floor(x1)), width() - 1, dirty.right() + 1});
        p.setPen(pal.record);
        for (int x = xa; x <= xb; ++x) {
            const double b0 = static_cast<double>(first) + (x - x0) * blocksPerPx;
            const size_t i0 = static_cast<size_t>(std::max(0.0, b0));
            if (i0 >= mins.size()) break;
            const size_t i1 = std::min(mins.size(), std::max(i0 + 1, static_cast<size_t>(std::max(0.0, b0 + blocksPerPx))));
            float lo = 0.f, hi = 0.f;
            for (size_t i = i0; i < i1; ++i) {
                lo = std::min(lo, mins[i]);
                hi = std::max(hi, maxs[i]);
            }
            const double y0 = mid - std::clamp(hi, -1.f, 1.f) * half;
            const double y1 = mid - std::clamp(lo, -1.f, 1.f) * half;
            p.drawLine(QPointF(x + 0.5, y0), QPointF(x + 0.5, std::max(y1, y0 + 1)));
        }
    }
    p.restore();
}

void WaveformView::paintEvent(QPaintEvent* ev) {
    const Palette& pal = colors();
    QPainter p(this);
    p.setClipRect(ev->rect());
    p.fillRect(rect(), pal.surface);
    const QRect ruler(0, 0, width(), kRulerH);
    const QRect wave(0, kRulerH, width(), height() - kRulerH);
    p.fillRect(ruler, pal.panel);
    p.setPen(pal.border);
    p.drawLine(0, kRulerH - 1, width(), kRulerH - 1);
    const int left = static_cast<int>(tl_->leftMargin());
    const int lanes = lanesShown();

    // Lane backgrounds
    for (int l = 0; l < lanes; ++l) {
        const QRectF lr(left, laneTop(l), width() - left, rowHeight(l));
        if (l >= c_->laneCount()) {  // the extra row: a faint drop zone with a dashed top edge
            QColor zone = overNewRow_ && clipDrag_ == ClipDrag::Move ? pal.accent : pal.textFaint;
            zone.setAlpha(overNewRow_ && clipDrag_ == ClipDrag::Move ? 30 : 18);
            p.fillRect(lr, zone);
            p.setPen(QPen(pal.border, 1, Qt::DashLine));
            p.drawLine(QPointF(left, lr.top() + 0.5), QPointF(width(), lr.top() + 0.5));
            if (lr.height() < 30) {  // the thin bar: a "+" in its middle
                p.setPen(pal.textMuted);
                p.setFont(uiFont(8, true));
                p.drawText(lr, Qt::AlignCenter, QStringLiteral("+"));
            }
            continue;
        }
        if (l % 2 == 1) {
            QColor alt = pal.panel;
            alt.setAlpha(60);
            p.fillRect(lr, alt);
        }
        if (l > 0) {
            p.setPen(pal.border);
            p.drawLine(QPointF(left, lr.top()), QPointF(width(), lr.top()));
        }
    }
    // Loop range
    if (const auto& loop = c_->loopRange()) {
        const double x0 = tl_->xForTime(loop->first), x1 = tl_->xForTime(loop->second);
        QColor edge = pal.info;
        edge.setAlpha(c_->loopEnabled() ? 220 : 90);
        p.fillRect(QRectF(x0, 0, x1 - x0, 4), edge);
    }
    // Analysed section
    if (c_->project().analysis.range) {
        const auto [a, b] = *c_->project().analysis.range;
        QColor fill = pal.accent;
        fill.setAlpha(14);
        p.fillRect(QRectF(tl_->xForTime(a), kRulerH, tl_->xForTime(b) - tl_->xForTime(a), wave.height()), fill);
    }
    paintBeatGrid(p, *tl_, *c_, QRect(0, 0, width(), height()), true);

    // Time labels on the ruler, right-aligned in seconds.
    p.setFont(uiFont(7.5));
    p.setPen(pal.textFaint);
    const double rightS = tl_->timeForX(width());
    // At least ~70 px between labels (from the zoom, not the shared view width, which is the
    // width of whichever editor view was resized last).
    double step = 60;
    for (double s : {0.5, 1.0, 5.0, 10.0, 30.0, 60.0})
        if (s * tl_->pixelsPerSecond() >= 70.0) {
            step = s;
            break;
        }
    for (double t = std::ceil(tl_->scrollS() / step) * step; t < rightS; t += step) {
        const double x = tl_->xForTime(t);
        p.drawLine(QPointF(x, kRulerH - 4), QPointF(x, kRulerH - 1));
        p.drawText(QPointF(x + 2, kRulerH - 4), timeLabel(t));
    }

    // Clips
    const std::vector<AudioClip> clips = c_->clips();
    if (!clips.empty()) {
        float absPeak = 1e-6f;
        for (const AudioClip& c : clips)
            if (const WaveformPeaks* pk = c_->sourcePeaks(c.take)) absPeak = std::max(absPeak, pk->absPeak());
        const float norm = 0.95f / absPeak;
        for (const AudioClip& c : clips) {
            if (clipDrag_ != ClipDrag::None && c.id == dragOrigin_.id) continue;
            paintClip(p, c, ev->rect(), norm, false);
        }
        if (clipDrag_ != ClipDrag::None) paintClip(p, dragPreview_, ev->rect(), norm, true);
    } else {
        p.setPen(pal.textFaint);
        p.setFont(uiFont(9.5));
        const QString msg = c_->audioLoading()  ? c_->busyText()
                            : c_->audioMissing() ? tr("Audio file not found — File › Relink Audio…")
                                : c_->project().clipsEdited
                                      ? tr("No audio clips — record a take (Ctrl+Shift+N) or undo (Ctrl+Z)")
                                      : tr("Drop a WAV, FLAC or MP3 file here, or use File › Import Audio (Ctrl+I)");
        if (!c_->recorder()->active()) p.drawText(wave, Qt::AlignCenter, msg);
    }
    // The loop range (right-drag) over the clips: a faint tint with edges you can drag.
    if (const auto& loop = c_->loopRange()) {
        const double x0 = tl_->xForTime(loop->first), x1 = tl_->xForTime(loop->second);
        QColor fill = pal.info;
        fill.setAlpha(c_->loopEnabled() ? 40 : 22);
        p.fillRect(QRectF(x0, kRulerH, x1 - x0, height() - kRulerH), fill);
        QColor edge = pal.info;
        edge.setAlpha(c_->loopEnabled() ? 200 : 110);
        p.setPen(QPen(edge, loopEdge_ != 0 ? 2.0 : 1.0));
        p.drawLine(QPointF(x0, kRulerH), QPointF(x0, height()));
        p.drawLine(QPointF(x1, kRulerH), QPointF(x1, height()));
    }
    paintLiveTake(p, ev->rect());
    paintTranscribingIn(p, *c_, *tl_, QRectF(left, kRulerH, width() - left, height() - kRulerH), true);
    // Left gutter with lane names
    p.fillRect(QRect(0, kRulerH, left, wave.height()), pal.panel);
    p.setFont(uiFont(7.5, true));
    const int selLane = c_->selectedLane();
    for (int l = 0; l < lanes; ++l) {
        const QRectF lr(0, laneTop(l), left, rowHeight(l));
        if (lr.height() < 20) continue;  // the thin "+" bar has no gutter of its own
        // The selected lane's gutter is raised (under its switches, not over them).
        if (l == selLane && l < c_->laneCount()) p.fillRect(lr.adjusted(0, 1, -1, 0), pal.raised);
        // Record arm: a ring in each lane's gutter, filled red where the next take goes.
        {
            const Recorder* rec = c_->recorder();
            const int target = rec->active() ? rec->liveLane() : rec->armedLane();
            const bool armed = target == l || (target >= c_->laneCount() && l == c_->laneCount());
            p.save();
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(QPen(armed ? pal.record : pal.textFaint, 1.2));
            p.setBrush(armed ? QBrush(pal.record) : Qt::NoBrush);
            p.drawEllipse(armCenter(l), 4.0, 4.0);
            p.restore();
        }
        if (l >= c_->laneCount()) {  // the empty lane shown while a clip is dragged or a take goes there
            p.setPen(pal.textMuted);
            p.drawText(lr.adjusted(0, 0, 0, lr.height() >= 34 ? -12 : 0), Qt::AlignCenter,
                       recordsNewLane() && clipDrag_ != ClipDrag::Move ? tr("new") : tr("+"));
            continue;
        }
        // Lane colour stripe, name, and M / REF badges (click: select, right-click: menu).
        LaneSettings ls = c_->laneSettings(l);
        if (muteDrag_ && muteLanes_.count(l)) ls.muted = *muteDrag_;  // the drag shows what it will do
        // The mute switch (FL Studio's green light): lit while the lane is heard.
        {
            p.save();
            p.setRenderHint(QPainter::Antialiasing);
            const QPointF mc = muteCenter(l);
            if (ls.muted) {  // an unlit light: a dark dot, not a ring (the ring is record arm)
                p.setPen(QPen(pal.window, 1.0));
                p.setBrush(pal.borderHover);
                p.drawEllipse(mc, 3.6, 3.6);
            } else {
                QColor glow = pal.success;
                glow.setAlpha(60);
                p.setPen(Qt::NoPen);
                p.setBrush(glow);
                p.drawEllipse(mc, 6.0, 6.0);
                QRadialGradient g(mc - QPointF(1.2, 1.2), 4.5);
                g.setColorAt(0, pal.success.lighter(150));
                g.setColorAt(1, pal.success);
                p.setBrush(g);
                p.setPen(QPen(pal.success.darker(130), 0.8));
                p.drawEllipse(mc, 3.8, 3.8);
            }
            p.restore();
        }
        QColor stripe = laneColor(l);
        if (ls.muted) stripe.setAlpha(70);
        p.fillRect(QRectF(0, lr.top() + 2, 3, lr.height() - 3), stripe);
        p.setPen(ls.muted ? pal.textFaint : (l == selLane ? pal.text : pal.textMuted));
        const QString name = ls.name.empty() ? (l == 0 ? tr("REC") : tr("L%1").arg(l + 1))
                                             : p.fontMetrics().elidedText(QString::fromStdString(ls.name),
                                                                          Qt::ElideRight, left - 8);
        const bool roomy = lr.height() >= 34;
        p.drawText(roomy ? QRectF(4, lr.top() + 3, left - 6, 12) : lr.adjusted(16, 0, -14, 0),
                   roomy ? (Qt::AlignHCenter | Qt::AlignTop) : Qt::AlignCenter, name);
        if (roomy && (ls.muted || ls.reference || std::abs(ls.gain - 1.0) > 1e-3)) {
            p.setFont(uiFont(6.5, true));
            QString badge = ls.muted ? tr("M") : ls.reference ? tr("REF") : QString();
            if (!ls.muted && std::abs(ls.gain - 1.0) > 1e-3) {
                const double db = 20.0 * std::log10(std::max(1e-4, ls.gain));
                badge += (badge.isEmpty() ? "" : " ") + QString("%1%2").arg(db > 0 ? "+" : "").arg(db, 0, 'f', 0);
            }
            p.setPen(ls.muted ? pal.record : laneColor(l));
            p.drawText(QRectF(4, lr.top() + 15, left - 6, 11), Qt::AlignHCenter | Qt::AlignTop, badge);
            p.setFont(uiFont(7.5, true));
        }
        if (l > 0) {
            p.setPen(pal.border);
            p.drawLine(QPointF(0, lr.top()), QPointF(left, lr.top()));
        }
    }
    p.setPen(pal.border);
    p.drawLine(left - 1, kRulerH, left - 1, height());

    // The flags in the ruler: 1 is bar 1 (drag it to move the downbeat), the others are the
    // user's (app/flags.h); a dashed line down the lanes while one is dragged.
    if (flagDrag_) {
        const double fx = tl_->xForTime(flagDrag_->second);
        if (fx >= left) {
            p.save();
            p.setPen(QPen(pal.info, 1.2, Qt::DashLine));
            p.drawLine(QPointF(fx, 0), QPointF(fx, height()));
            p.restore();
        }
    }
    if (c_->durationS() > 0) paintFlags(p, *tl_, *c_, QRect(left, 0, width() - left, kRulerH - 1), flagDrag_);

    // Playhead
    const double px = tl_->xForTime(c_->positionS());
    if (px >= left) {
        p.setPen(QPen(pal.accent, 1.5));
        p.drawLine(QPointF(px, 0), QPointF(px, height()));
        p.setBrush(pal.accent);
        p.setPen(Qt::NoPen);
        p.drawPolygon(QPolygonF({{px - 5, 0}, {px + 5, 0}, {px, 7}}));
    }
    if (const QRect col(static_cast<int>(px) - 1, 0, 3, height()); ev->region().intersected(col) == QRegion(col))
        lastPlayheadX_ = px;
}

double WaveformView::snap(double t, bool force) const {
    if (!force) return t;
    const TempoMap& tm = c_->project().tempoMap;
    const Tick g = gridTicks(c_->project().settings.grid);
    const double tick = std::round(tm.secondsToTicks(t) / static_cast<double>(g)) * static_cast<double>(g);
    return tm.ticksToSeconds(tick);
}

int WaveformView::nearLoopEdge(double x) const {
    const auto& loop = c_->loopRange();
    if (!loop || x < tl_->leftMargin()) return 0;
    const double x0 = tl_->xForTime(loop->first), x1 = tl_->xForTime(loop->second);
    const double d0 = std::abs(x - x0), d1 = std::abs(x - x1);
    if (std::min(d0, d1) > 5.0) return 0;
    return d0 <= d1 ? -1 : 1;
}

bool WaveformView::nearPlayhead(double x) const {
    return std::abs(x - tl_->xForTime(c_->positionS())) <= 6;
}

int WaveformView::flagAt(QPointF pos) const {
    if (pos.y() >= 13 || c_->durationS() <= 0 || pos.x() < tl_->leftMargin()) return 0;
    const std::vector<Flag> flags = allFlags(c_->project());
    for (auto it = flags.rbegin(); it != flags.rend(); ++it) {  // the later tags lie on top
        const double x = tl_->xForTime(it->timeS);
        if (flagTag(*it, x, 1).adjusted(-3, -1, 1, 1).contains(pos)) return it->number;
    }
    return 0;
}

void WaveformView::mousePressEvent(QMouseEvent* e) {
    if (e->position().x() < tl_->leftMargin()) {
        // The mute switch: click mutes or unmutes, drag over others to set them the same;
        // Ctrl+click solos (as does a right-click, in the menu event).
        if (e->button() == Qt::LeftButton) {
            if (const int lane = muteSwitchAt(e->position()); lane >= 0) {
                if (e->modifiers() & Qt::ControlModifier) {
                    c_->soloLane(lane);
                    return;
                }
                muteDrag_ = !c_->laneSettings(lane).muted;
                muteLanes_ = {lane};
                update();
                return;
            }
        }
        // The lane gutter: a click selects the lane (Analyze then listens to that lane).
        if (e->button() == Qt::LeftButton && e->position().y() >= kRulerH) {
            const int lane = laneAt(e->position().y());
            if (c_->recorder()->active()) return;
            // The record-arm ring: the next take goes to this lane (again: disarm).
            if (QLineF(e->position(), armCenter(lane)).length() <= 7.0 || lane >= c_->laneCount()) {
                c_->recorder()->armLane(lane);
                return;
            }
            if (lane < c_->laneCount()) c_->selectLane(lane == c_->selectedLane() && c_->selectedClip().empty() ? -1 : lane);
        }
        return;
    }
    const double t = std::max(0.0, tl_->timeForX(e->position().x()));
    // While recording the take keeps its place: only panning (the playhead and the clips stay).
    if (c_->recorder()->active() && e->button() != Qt::MiddleButton) return;
    if (e->button() == Qt::MiddleButton) {  // pan
        panning_ = true;
        panScrollS_ = tl_->scrollS();
        panX_ = e->position().x();
        setCursor(Qt::ClosedHandCursor);
        return;
    }
    if (const int flag = e->button() == Qt::LeftButton ? flagAt(e->position()) : 0) {
        flagDrag_ = std::make_pair(flag, flagTime(c_->project(), flag).value_or(0.0));
        flagGrabX_ = e->position().x();
        setCursor(Qt::SizeHorCursor);
        update();
        return;
    }
    // Right button: a drag marks a range (the loop range); a click opens the menu.
    if (e->button() == Qt::RightButton) {
        dragStart_ = t;
        dragging_ = false;
        return;
    }
    if (e->button() != Qt::LeftButton) return;
    // An edge of the loop range: drag it (the playhead wins when they meet).
    if (!nearPlayhead(e->position().x())) {
        if (const int edge = nearLoopEdge(e->position().x())) {
            loopEdge_ = edge;
            setCursor(Qt::SizeHorCursor);
            update();
            return;
        }
    }
    // A warp marker wins over the playhead (a double-click that added it put the playhead there).
    if (!(e->modifiers() & Qt::ShiftModifier))
        if (const Hit wh = hitTest(e->position()); wh.clip && wh.part == Part::Body)
            if (const int i = warpMarkerAt(*wh.clip, e->position()); i >= 0) {  // drag a warp marker
                c_->selectClip(wh.clip->id);
                clipDrag_ = ClipDrag::Warp;
                warpIndex_ = i;
                dragOrigin_ = dragPreview_ = *wh.clip;
                dragGrabT_ = tl_->timeForX(e->position().x());
                clipMoved_ = false;
                setCursor(Qt::SizeHorCursor);
                return;
            }
    // Grab the playhead (or click/drag in the ruler) to scrub.
    // The playhead snaps to the grid (Alt: free), as the loop range and flags do.
    const bool snapOn = !(e->modifiers() & Qt::AltModifier);
    if (nearPlayhead(e->position().x()) || e->position().y() < kRulerH) {
        scrubbing_ = true;
        c_->seek(std::min(snap(t, snapOn), c_->durationS()));
        setCursor(Qt::SizeHorCursor);
        return;
    }
    const Hit h = (e->modifiers() & Qt::ShiftModifier) ? Hit{} : hitTest(e->position());
    c_->selectClip(h.clip ? h.clip->id : std::string());
    if (h.clip && h.part != Part::Body) {
        clipDrag_ = h.part == Part::Header ? ClipDrag::Move : h.part == Part::LeftEdge ? ClipDrag::TrimLeft : ClipDrag::TrimRight;
        dragOrigin_ = dragPreview_ = *h.clip;
        dragGrabT_ = tl_->timeForX(e->position().x());
        clipMoved_ = false;
        setCursor(clipDrag_ == ClipDrag::Move ? Qt::ClosedHandCursor : Qt::SizeHorCursor);
        return;
    }
    // Left button elsewhere only scrubs.
    scrubbing_ = true;
    c_->seek(std::min(snap(t, snapOn), c_->durationS()));
    setCursor(Qt::SizeHorCursor);
}

void WaveformView::mouseMoveEvent(QMouseEvent* e) {
    if (panning_) {
        tl_->setScroll(panScrollS_ - (e->position().x() - panX_) / tl_->pixelsPerSecond());
        return;
    }
    if (muteDrag_) {
        if (e->position().y() >= kRulerH) {
            const int lane = laneAt(e->position().y());
            if (lane >= 0 && lane < c_->laneCount() && muteLanes_.insert(lane).second) update();
        }
        return;
    }
    if (flagDrag_) {
        // Flags snap to the grid like the loop range (Alt: free); bar 1 is placed freely.
        const double t = std::clamp(tl_->timeForX(e->position().x()), 0.0, std::max(0.0, c_->durationS()));
        flagDrag_->second = flagDrag_->first == 1 ? t : snap(t, !(e->modifiers() & Qt::AltModifier));
        update();
        return;
    }
    if (loopEdge_ != 0) {
        if (const auto loop = c_->loopRange()) {
            const double t = snap(std::max(0.0, tl_->timeForX(e->position().x())), !(e->modifiers() & Qt::AltModifier));
            if (loopEdge_ < 0) c_->setLoopRange(std::make_pair(std::min(t, loop->second - 0.05), loop->second));
            else c_->setLoopRange(std::make_pair(loop->first, std::max(t, loop->first + 0.05)));
        }
        return;
    }
    if (scrubbing_) {
        const double t = std::clamp(snap(std::max(0.0, tl_->timeForX(e->position().x())), !(e->modifiers() & Qt::AltModifier)),
                                    0.0, c_->durationS());
        c_->seek(t);
        // Keep the playhead in view while dragging past the edges.
        if (e->position().x() > width() - 10) tl_->setScroll(tl_->scrollS() + 8 / tl_->pixelsPerSecond());
        else if (e->position().x() < tl_->leftMargin() + 10) tl_->setScroll(tl_->scrollS() - 8 / tl_->pixelsPerSecond());
        return;
    }
    if (clipDrag_ != ClipDrag::None) {
        const double t = tl_->timeForX(e->position().x());
        const bool snapOn = !(e->modifiers() & Qt::AltModifier);
        if (!clipMoved_ && std::abs(tl_->xForTime(t) - tl_->xForTime(dragGrabT_)) < 3 &&
            (clipDrag_ != ClipDrag::Move || laneAt(e->position().y()) == dragOrigin_.lane))
            return;
        clipMoved_ = true;
        AudioClip c = dragOrigin_;
        const WaveformPeaks* src = c_->sourcePeaks(c.take);
        const double offset = c.startS - c.sourceStartS;  // timeline time of the source's start
        const double srcEnd = src ? offset + src->durationS() : c.endS();
        // Clips never overlap on a lane: they stop flush against the neighbour (app/clips.h).
        if (clipDrag_ == ClipDrag::Warp) {
            // The marker follows the mouse (on the grid; Alt: free), within its neighbours.
            const double grab = dragOrigin_.startS + dragOrigin_.warp[static_cast<size_t>(warpIndex_)].timeS;
            c = warpedPreview(dragOrigin_, warpIndex_, snap(grab + (t - dragGrabT_), snapOn));
            dragPreview_ = c;
            update(clipRect(c).toAlignedRect().adjusted(-4, -4, 4, 4));
            return;
        }
        if (clipDrag_ == ClipDrag::Move) {
            c.lane = std::clamp(laneAt(e->position().y()), 0, c_->laneCount());
            const bool over = c.lane >= c_->laneCount();
            if (over != overNewRow_ || extraTarget_ < 1.0) {
                overNewRow_ = over;
                updateExtraRow();  // the thin bar shows once the clip moves; it grows while held over it
            }
            c.startS = freeClipStart(c_->project(), c.id, c.lane,
                                     snap(dragOrigin_.startS + (t - dragGrabT_), snapOn), c.lengthS);
        } else if (clipDrag_ == ClipDrag::TrimLeft) {
            const double lo = std::max({0.0, offset, clipRoom(c_->project(), c.id).first});
            const double s = std::clamp(snap(t, snapOn), std::min(lo, c.endS() - 0.05), c.endS() - 0.05);
            c.sourceStartS = s - offset;
            c.lengthS = c.endS() - s;
            c.startS = s;
        } else {
            const double hi = std::min(srcEnd, clipRoom(c_->project(), c.id).second);
            const double end = std::clamp(snap(t, snapOn), c.startS + 0.05, std::max(c.startS + 0.05, hi));
            c.lengthS = end - c.startS;
        }
        dragPreview_ = c;
        update();
        return;
    }
    if (!dragStart_) {
        if (const int edge = nearLoopEdge(e->position().x()); edge != 0 && !nearPlayhead(e->position().x())) {
            setCursor(Qt::SizeHorCursor);
            setToolTip(edge < 0 ? tr("Drag to move the start of the loop range (Alt: no snapping)")
                                : tr("Drag to move the end of the loop range (Alt: no snapping)"));
            return;
        }
        if (const int lane = muteSwitchAt(e->position()); lane >= 0) {
            setCursor(Qt::PointingHandCursor);
            setToolTip(c_->laneSettings(lane).muted
                           ? tr("Muted - click to hear the lane again (drag over other lanes to set them too).\n"
                                "Right-click or Ctrl+click: solo, only this lane heard")
                           : tr("Heard - click to mute the lane (drag over other lanes to mute them too).\n"
                                "Right-click or Ctrl+click: solo, only this lane heard (again: every lane)"));
            return;
        }
        if (e->position().x() < tl_->leftMargin() && e->position().y() >= kRulerH) {
            const int lane = laneAt(e->position().y());
            const bool ring = QLineF(e->position(), armCenter(lane)).length() <= 7.0 || lane >= c_->laneCount();
            setCursor(ring ? Qt::PointingHandCursor : Qt::ArrowCursor);
            setToolTip(ring ? tr("Arm for recording: the next take (the record button, Ctrl+Shift+N) goes to this lane,\n"
                                 "over what it has from the playhead. Click again to disarm.")
                            : tr("Click: select the lane (Analyze then listens to it). Right-click: lane menu"));
            return;
        }
        if (const int flag = flagAt(e->position())) {
            setCursor(Qt::SizeHorCursor);
            setToolTip(flag == 1 ? tr("Flag 1: bar 1 - drag to move the downbeat (the bar lines follow).\n"
                                      "Shift+1 plays from here.")
                                 : tr("Flag %1 - drag to move it (Alt: no snapping), click to go there.\n"
                                      "Shift+%1 plays from here. Right-click: rename or delete.").arg(flag));
        } else if (nearPlayhead(e->position().x()) && e->position().x() >= tl_->leftMargin() &&
                   [this, e] {  // a warp marker under the mouse wins (as on press)
                       const Hit wh = hitTest(e->position());
                       return !(wh.clip && wh.part == Part::Body && warpMarkerAt(*wh.clip, e->position()) >= 0);
                   }()) {
            setCursor(Qt::SizeHorCursor);
        } else if (e->position().y() < kRulerH) {
            setCursor(Qt::PointingHandCursor);
            setToolTip({});
        } else {
            const Hit h = hitTest(e->position());
            const int warp = h.clip && h.part == Part::Body ? warpMarkerAt(*h.clip, e->position()) : -1;
            const std::pair<std::string, int> hover{warp >= 0 ? h.clip->id : std::string(), warp};
            if (hover != hoverWarp_) {
                hoverWarp_ = hover;
                update();
            }
            if (warp >= 0 || h.part == Part::LeftEdge || h.part == Part::RightEdge) setCursor(Qt::SizeHorCursor);
            else if (h.part == Part::Header) setCursor(Qt::OpenHandCursor);
            else setCursor(Qt::ArrowCursor);
            setToolTip(warp >= 0 ? tr("Drag the warp marker: the audio on each side stretches or squeezes (Alt: off the grid).\n"
                                      "Double-click to remove it.")
                       : h.part == Part::Header ? tr("Drag to move the clip (Alt: no snapping), also to another lane")
                       : h.part == Part::LeftEdge || h.part == Part::RightEdge ? tr("Drag to trim the clip")
                       : h.part == Part::Body ? tr("Double-click to add a warp marker (to fix the timing)")
                                              : QString());
        }
        return;
    }
    const double t = std::max(0.0, tl_->timeForX(e->position().x()));
    if (!dragging_ && std::abs(tl_->xForTime(t) - tl_->xForTime(*dragStart_)) > 4) dragging_ = true;
    if (dragging_) {
        const bool snapOn = !(e->modifiers() & Qt::AltModifier);
        double a = snap(std::min(*dragStart_, t), snapOn), b = snap(std::max(*dragStart_, t), snapOn);
        c_->setLoopRange(std::make_pair(a, b));
    }
}

void WaveformView::keyPressEvent(QKeyEvent* e) {
    const std::string sel = c_->selectedClip();
    if (e->key() == Qt::Key_Escape && c_->loopRange()) {
        c_->setLoopRange(std::nullopt);
    } else if (e->key() == Qt::Key_Escape && !sel.empty()) {
        c_->selectClip({});
    } else if (e->key() == Qt::Key_S && e->modifiers() == Qt::NoModifier && c_->hasAudio()) {
        c_->splitClips();
    } else if ((e->key() == Qt::Key_Delete || e->key() == Qt::Key_Backspace) && !sel.empty()) {
        c_->deleteClip(sel);
    } else if (e->key() == Qt::Key_M && e->modifiers() == Qt::NoModifier && !sel.empty()) {
        for (const AudioClip& c : c_->clips())
            if (c.id == sel) c_->setClipMuted(sel, !c.muted);
    } else {
        QWidget::keyPressEvent(e);
        return;
    }
    e->accept();
}

void WaveformView::mouseReleaseEvent(QMouseEvent* e) {
    if (e->button() == Qt::MiddleButton && panning_) {
        panning_ = false;
        setCursor(Qt::ArrowCursor);
        return;
    }
    if (e->button() == Qt::LeftButton && muteDrag_) {
        const bool muted = *muteDrag_;
        const std::vector<int> lanes(muteLanes_.begin(), muteLanes_.end());
        muteDrag_.reset();
        muteLanes_.clear();
        c_->setLanesMuted(lanes, muted);
        update();
        return;
    }
    if (e->button() == Qt::LeftButton && flagDrag_) {
        const auto [flag, t] = *flagDrag_;
        const double dur = c_->durationS();
        flagDrag_.reset();
        setCursor(Qt::ArrowCursor);
        if (std::abs(e->position().x() - flagGrabX_) >= 3.0) {
            if (flag == 1) c_->edit(tr("Move bar 1"), [&](Project& p) { setDownbeat(p, t, dur); });
            else c_->edit(tr("Move flag %1").arg(flag), [&, flag = flag, t = t](Project& p) { moveFlag(p, flag, t); });
        } else {  // a click on the flag: go there
            c_->seek(std::clamp(flagTime(c_->project(), flag).value_or(t), 0.0, dur));
        }
        update();
        return;
    }
    if (e->button() == Qt::LeftButton && loopEdge_ != 0) {
        loopEdge_ = 0;
        setCursor(Qt::SizeHorCursor);
        update();
        return;
    }
    if (e->button() == Qt::LeftButton && scrubbing_) {
        scrubbing_ = false;
        setCursor(Qt::SizeHorCursor);
        return;
    }
    if (e->button() == Qt::LeftButton && clipDrag_ != ClipDrag::None) {
        const ClipDrag d = clipDrag_;
        clipDrag_ = ClipDrag::None;
        overNewRow_ = false;
        setCursor(Qt::ArrowCursor);
        if (clipMoved_ && !(dragPreview_ == dragOrigin_)) {
            if (d == ClipDrag::Move) c_->moveClip(dragOrigin_.id, dragPreview_.startS, dragPreview_.lane);
            else if (d == ClipDrag::Warp)
                c_->moveWarpMarker(dragOrigin_.id, warpIndex_,
                                   dragPreview_.startS + dragPreview_.warp[static_cast<size_t>(warpIndex_)].timeS);
            else c_->trimClip(dragOrigin_.id, dragPreview_.startS, dragPreview_.endS());
        } else if (!clipMoved_) {
            c_->seek(std::clamp(dragGrabT_, 0.0, c_->durationS()));
        }
        updateExtraRow();  // the bar goes (a new lane takes the full row's place as it is)
        update();
        return;
    }
    if (e->button() != Qt::RightButton || !dragStart_) return;
    suppressMenu_ = dragging_;  // the drag marked a range: no context menu on this release
    dragStart_.reset();
    dragging_ = false;
}

void WaveformView::wheelEvent(QWheelEvent* e) {
    const double t = tl_->timeForX(e->position().x());
    const double delta = e->angleDelta().y() != 0 ? e->angleDelta().y() : e->angleDelta().x();
    if (e->modifiers() & Qt::ControlModifier) {
        tl_->zoom(std::pow(1.0015, delta), t);
    } else {
        tl_->setScroll(tl_->scrollS() - delta / tl_->pixelsPerSecond() * 0.6);
    }
    e->accept();
}

void WaveformView::contextMenuEvent(QContextMenuEvent* e) {
    if (suppressMenu_ || dragging_) {
        suppressMenu_ = false;
        return;
    }
    if (const int lane = muteSwitchAt(e->pos()); lane >= 0) {  // right-click the switch: solo
        c_->soloLane(lane);
        return;
    }
    QMenu m(this);
    if (const int flag = flagAt(e->pos())) {
        m.addSection(flag == 1 ? tr("Flag 1 (bar 1)") : tr("Flag %1").arg(flag));
        m.addAction(tr("&Play from Here\tShift+%1").arg(flag), this, [this, flag] { c_->playFromFlag(flag); });
        if (flag > 1) {
            m.addAction(tr("&Rename Flag…"), this, [this, flag] {
                const Flag* f = findFlag(c_->project(), flag);
                bool ok = false;
                const QString name = QInputDialog::getText(this, tr("Rename Flag %1").arg(flag), tr("Name:"),
                                                           QLineEdit::Normal, f ? QString::fromStdString(f->name) : QString(),
                                                           &ok);
                if (ok)
                    c_->edit(tr("Rename flag %1").arg(flag),
                             [&](Project& p) { renameFlag(p, flag, name.trimmed().toStdString()); });
            });
            m.addAction(tr("&Delete Flag"), this, [this, flag] {
                c_->edit(tr("Delete flag %1").arg(flag), [&](Project& p) { removeFlag(p, flag); });
            });
        }
        m.exec(e->globalPos());
        return;
    }
    if (e->pos().x() < tl_->leftMargin()) {
        if (e->pos().y() < kRulerH) return;
        const int lane = laneAt(e->pos().y());
        if (lane >= c_->laneCount()) return;
        laneMenu(m, lane);
        m.exec(e->globalPos());
        return;
    }
    const double t = std::max(0.0, tl_->timeForX(e->pos().x()));
    const Hit h = hitTest(e->pos());
    if (h.clip) {
        const AudioClip clip = *h.clip;
        c_->selectClip(clip.id);
        m.addSection(c_->clipName(clip));
        const bool canAnalyze = c_->hasAudio() && !c_->analysisRunning();
        QAction* an = m.addAction(tr("&Analyze Clip"), this, [this, clip] {
            AnalysisScope s;
            s.kind = AnalysisScope::Kind::Clip;
            s.lane = clip.lane;
            s.clip = clip.id;
            c_->analyze(std::nullopt, s);
        });
        setIcon(an, "analyze");
        an->setToolTip(tr("Transcribe only this clip. Its notes replace the notes this lane gave before there,\n"
                          "and are tinted in the lane's colour."));
        an->setEnabled(canAnalyze);
        const auto& loop = c_->loopRange();
        QAction* anLoop = m.addAction(tr("Analyze &Loop Range in This Lane"), this, [this, clip] {
            AnalysisScope s;
            s.kind = AnalysisScope::Kind::Lane;
            s.lane = clip.lane;
            c_->analyze(c_->loopRange(), s);
        });
        anLoop->setEnabled(canAnalyze && loop && loop->first < clip.endS() && loop->second > clip.startS);
        m.addSeparator();
        {
            // Warp markers: fix the take's timing by stretching parts of it.
            QMenu* warp = m.addMenu(tr("&Warp"));
            setIcon(warp->menuAction(), "warp");
            const int at = warpMarkerAt(clip, e->pos());
            const double tt = tl_->timeForX(e->pos().x());
            QAction* add = warp->addAction(tr("&Add Warp Marker Here\tDouble-click"), this,
                                           [this, clip, tt] { c_->addWarpMarker(clip.id, tt); });
            add->setEnabled(at < 0 && tt > clip.startS && tt < clip.endS());
            QAction* rm = warp->addAction(tr("&Remove This Marker\tDouble-click"), this,
                                          [this, clip, at] { c_->removeWarpMarker(clip.id, at); });
            rm->setEnabled(at >= 0);
            QAction* clr = warp->addAction(tr("&Clear Warp Markers"), this, [this, clip] { c_->clearWarp(clip.id); });
            clr->setEnabled(!clip.warp.empty());
            warp->addSeparator();
            QAction* help = warp->addAction(tr("Put markers on three notes, drag the middle one:\n"
                                               "one side is squeezed, the other stretched (pitch kept)."));
            help->setEnabled(false);
        }
        QAction* split = m.addAction(tr("Split at Playhead\tS"), this, [this] { c_->splitClips(); });
        split->setEnabled(c_->positionS() > clip.startS && c_->positionS() < clip.endS());
        m.addAction(clip.muted ? tr("Unmute Clip\tM") : tr("Mute Clip\tM"), this,
                    [this, clip] { c_->setClipMuted(clip.id, !clip.muted); });
        // Gain: a slider in the menu (applied on release, one undo step), normalise, reset.
        QMenu* gainMenu = m.addMenu(tr("Clip &Gain"));
        {
            auto* w = new QWidget;
            auto* h = new QHBoxLayout(w);
            h->setContentsMargins(10, 4, 10, 4);
            auto* slider = new QSlider(Qt::Horizontal);
            slider->setRange(-24, 24);
            slider->setMinimumWidth(160);
            const int db = static_cast<int>(std::lround(20.0 * std::log10(std::max(1e-4, clip.gain))));
            slider->setValue(std::clamp(db, -24, 24));
            auto* label = new QLabel;
            label->setMinimumWidth(48);
            auto showDb = [label](int v) { label->setText(QString("%1%2 dB").arg(v > 0 ? "+" : "").arg(v)); };
            showDb(slider->value());
            h->addWidget(slider, 1);
            h->addWidget(label);
            connect(slider, &QSlider::valueChanged, label, showDb);
            const std::string id = clip.id;
            auto apply = [this, slider, id] { c_->setClipGain(id, std::pow(10.0, slider->value() / 20.0)); };
            connect(slider, &QSlider::sliderReleased, this, apply);
            connect(slider, &QSlider::actionTriggered, this, [slider, apply](int action) {
                // Keyboard and page clicks (not dragging) apply at once.
                if (action != QAbstractSlider::SliderMove) QMetaObject::invokeMethod(slider, apply, Qt::QueuedConnection);
            });
            auto* act = new QWidgetAction(gainMenu);
            act->setDefaultWidget(w);
            gainMenu->addAction(act);
        }
        gainMenu->addAction(tr("&Normalize (Loudest Peak at -1 dB)"), this, [this, clip] { c_->normalizeClip(clip.id); });
        gainMenu->addAction(tr("&Reset to 0 dB"), this, [this, clip] { c_->setClipGain(clip.id, 1.0); });
        m.addAction(tr("&Copy Clip\tCtrl+C"), this, [this, clip] { c_->copyClip(clip.id); });
        m.addAction(tr("Cu&t Clip\tCtrl+X"), this, [this, clip] { c_->cutClip(clip.id); });
        m.addAction(tr("&Duplicate Clip\tCtrl+D"), this, [this, clip] { c_->duplicateClip(clip.id); });
        m.addAction(tr("Delete Clip\tDel"), this, [this, clip] { c_->deleteClip(clip.id); });
        laneMenu(*m.addMenu(tr("La&ne: %1").arg(c_->laneName(clip.lane))), clip.lane);
        m.addSeparator();
    }
    if (c_->canPasteClip() && e->pos().y() >= kRulerH) {
        // The copied clip here, on this lane (or after what is in the way).
        const int lane = std::min(laneAt(e->pos().y()), c_->laneCount());
        m.addAction(tr("&Paste Clip Here\tCtrl+V"), this, [this, t, lane] { c_->pasteClip(t, lane); });
    }
    m.addAction(tr("Play from here"), this, [this, t] {
        c_->seek(t);
        c_->play();
    });
    m.addAction(tr("Add Flag Here\tAlt+T"), this, [this, t] {
        c_->addFlag(snap(t, true));
    });
    m.addAction(tr("Set downbeat (bar 1) here"), this, [this, t] {
        c_->edit(tr("Set downbeat"), [&](Project& p) { setDownbeat(p, t, c_->durationS()); });
    });
    m.addSeparator();
    QAction* analyze = m.addAction(tr("Analyze Loop Range (All Lanes)"), this, [this] { c_->analyze(c_->loopRange()); });
    analyze->setEnabled(c_->loopRange().has_value() && c_->hasAudio() && !c_->analysisRunning());
    QAction* cut = m.addAction(tr("Cut Audio in Loop Range"), this, [this] { c_->cutLoopRange(); });
    cut->setEnabled(c_->loopRange().has_value() && c_->hasAudio());
    cut->setToolTip(tr("Removes the audio inside the loop range from every lane (leaves silence)"));
    QAction* clear = m.addAction(tr("Clear loop range"), this, [this] { c_->setLoopRange(std::nullopt); });
    clear->setEnabled(c_->loopRange().has_value());
    m.exec(e->globalPos());
}

void WaveformView::laneMenu(QMenu& m, int lane) {
    const LaneSettings s = c_->laneSettings(lane);
    if (m.actions().isEmpty() && m.title().isEmpty()) m.addSection(c_->laneName(lane));
    QAction* an = m.addAction(tr("&Analyze This Lane"), this, [this, lane] {
        AnalysisScope sc;
        sc.kind = AnalysisScope::Kind::Lane;
        sc.lane = lane;
        c_->analyze(std::nullopt, sc);
    });
    setIcon(an, "analyze");
    an->setEnabled(c_->hasAudio() && !c_->analysisRunning());
    m.addSeparator();
    QAction* mute = m.addAction(tr("&Mute Lane"), this, [this, lane, s] { c_->setLaneMuted(lane, !s.muted); });
    mute->setCheckable(true);
    mute->setChecked(s.muted);
    QAction* solo = m.addAction(tr("&Solo Lane"), this, [this, lane] { c_->soloLane(lane); });
    solo->setCheckable(true);
    solo->setChecked(laneSoloed(c_->project(), lane));
    solo->setEnabled(c_->laneCount() > 1);
    QAction* ref = m.addAction(tr("&Reference Only"), this, [this, lane, s] { c_->setLaneReference(lane, !s.reference); });
    ref->setCheckable(true);
    ref->setChecked(s.reference);
    ref->setToolTip(tr("Heard, but left out when the whole recording is analysed"));
    m.addAction(tr("Re&name Lane…"), this, [this, lane] {
        bool ok = false;
        const QString name = QInputDialog::getText(this, tr("Rename Lane"), tr("Name:"), QLineEdit::Normal,
                                                   c_->laneName(lane), &ok);
        if (ok) c_->renameLane(lane, name);
    });
    QAction* reset = m.addAction(tr("Lane Volume to 0 dB"), this, [this, lane] { c_->setLaneGain(lane, 1.0); });
    reset->setEnabled(std::abs(s.gain - 1.0) > 1e-3);
}

}  // namespace fl::ui
