#include "gui/transcribing.h"

#include <QLinearGradient>
#include <QPainter>
#include <QWidget>
#include <algorithm>
#include <cmath>

#include "gui/controller.h"
#include "gui/theme.h"
#include "gui/timeline.h"

namespace fl::ui {

namespace {
constexpr double kPillW = 148, kPillH = 24;
}

QRectF transcribingPillRect(QPointF center) {
    return QRectF(center.x() - kPillW / 2, center.y() - kPillH / 2, kPillW, kPillH);
}

QPointF transcribingPillCenter(const QRectF& band, const QRectF& view) {
    QRectF vis = band.intersected(view);
    if (vis.isEmpty()) vis = band;
    const double half = kPillW / 2 + 4;
    const double x = std::clamp(vis.center().x(), view.left() + half, std::max(view.left() + half, view.right() - half));
    return QPointF(x, vis.top() + kPillH / 2 + 6);
}

QRectF paintTranscribingPill(QPainter& p, QPointF center, double fraction, double phaseS) {
    const Palette& pal = colors();
    const QRectF r = transcribingPillRect(center);
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    QColor shadow(0, 0, 0, pal.dark ? 90 : 40);
    p.setPen(Qt::NoPen);
    p.setBrush(shadow);
    p.drawRoundedRect(r.translated(0, 1.5), kPillH / 2, kPillH / 2);
    p.setBrush(pal.raised);
    p.setPen(QPen(pal.accent, 1.2));
    p.drawRoundedRect(r, kPillH / 2, kPillH / 2);
    // The progress, a thin line along the pill's bottom.
    const double f = std::clamp(fraction, 0.0, 1.0);
    if (f > 0.0) {
        p.setPen(QPen(pal.accent, 2.0, Qt::SolidLine, Qt::RoundCap));
        const double x0 = r.left() + kPillH / 2, x1 = r.right() - kPillH / 2;
        p.drawLine(QPointF(x0, r.bottom() - 3), QPointF(x0 + f * (x1 - x0), r.bottom() - 3));
    }
    // A spinner: an arc going round.
    const QRectF spin(r.left() + 8, r.center().y() - 6.5, 13, 13);
    p.setPen(QPen(pal.borderStrong, 2.0));
    p.drawEllipse(spin);
    p.setPen(QPen(pal.accent, 2.0, Qt::SolidLine, Qt::RoundCap));
    const int start = static_cast<int>(std::fmod(-phaseS * 360.0 * 1.2, 360.0) * 16);
    p.drawArc(spin, start, 100 * 16);
    p.setPen(pal.text);
    p.setFont(uiFont(8.0, true));
    p.drawText(r.adjusted(27, 0, -10, -1), Qt::AlignVCenter | Qt::AlignLeft,
               QObject::tr("Transcribing… %1 %").arg(std::lround(100 * f)));
    p.restore();
    return r;
}

void paintTranscribing(QPainter& p, const QRectF& band, double fraction, double phaseS) {
    if (band.width() < 1 || band.height() < 1) return;
    const Palette& pal = colors();
    p.save();
    QColor wash = pal.accent;
    wash.setAlpha(pal.dark ? 20 : 26);
    p.fillRect(band, wash);
    // What is done so far, a little stronger.
    const double f = std::clamp(fraction, 0.0, 1.0);
    if (f > 0.0) {
        QColor done = pal.accent;
        done.setAlpha(pal.dark ? 22 : 26);
        p.fillRect(QRectF(band.left(), band.top(), band.width() * f, band.height()), done);
    }
    // The sweep: a soft light, 1.6 s across, then round again.
    if (phaseS > 0.0) {
        const double w = std::clamp(band.width() * 0.25, 60.0, 260.0);
        const double t = std::fmod(phaseS / 1.6, 1.0);
        const double cx = band.left() - w + t * (band.width() + 2 * w);
        QLinearGradient g(cx - w, 0, cx + w, 0);
        QColor c0 = pal.accent, c1 = pal.accent;
        c0.setAlpha(0);
        c1.setAlpha(pal.dark ? 46 : 52);
        g.setColorAt(0.0, c0);
        g.setColorAt(0.5, c1);
        g.setColorAt(1.0, c0);
        p.fillRect(band.intersected(QRectF(cx - w, band.top(), 2 * w, band.height())), g);
    }
    // Edges.
    QColor edge = pal.accent;
    edge.setAlpha(110);
    p.setPen(QPen(edge, 1.0, Qt::DashLine));
    p.drawLine(QPointF(band.left() + 0.5, band.top()), QPointF(band.left() + 0.5, band.bottom()));
    p.drawLine(QPointF(band.right() - 0.5, band.top()), QPointF(band.right() - 0.5, band.bottom()));
    p.restore();
}


QRectF transcribingBand(const Controller& c, const TimelineModel& tl, const QRectF& area) {
    if (!c.analysisRunning()) return {};
    const auto [a, b] = c.analysisSpan();
    const double x0 = tl.xForTime(a), x1 = tl.xForTime(std::max(b, a));
    return QRectF(QPointF(x0, area.top()), QPointF(std::max(x1, x0 + 2.0), area.bottom())).intersected(area);
}

void paintTranscribingIn(QPainter& p, const Controller& c, const TimelineModel& tl, const QRectF& area, bool sweep) {
    if (!c.analysisRunning()) return;
    const auto [a, b] = c.analysisSpan();
    const double x0 = tl.xForTime(a), x1 = tl.xForTime(std::max(b, a));
    const QRectF full(QPointF(x0, area.top()), QPointF(std::max(x1, x0 + 2.0), area.bottom()));
    const double phase = c.analysisPhaseS();
    p.save();
    p.setClipRect(area, Qt::IntersectClip);
    paintTranscribing(p, full, c.analysisFraction(), sweep ? phase : 0.0);
    p.restore();
    const QRectF band = full.intersected(area);
    if (!band.isEmpty() && area.height() >= 36) paintTranscribingPill(p, transcribingPillCenter(band, area), c.analysisFraction(), phase);
}

void followTranscribing(QWidget* w, const Controller* c, const TimelineModel* tl, std::function<QRectF()> area,
                        bool sweep) {
    auto bandRect = [c, tl, area] {
        const QRectF a = area();
        return transcribingBand(*c, *tl, a).toAlignedRect().adjusted(-2, -2, 2, 2);
    };
    auto pillRect = [c, tl, area] {
        const QRectF a = area();
        const QRectF band = transcribingBand(*c, *tl, a);
        if (band.isEmpty()) return QRect();
        return transcribingPillRect(transcribingPillCenter(band, a)).toAlignedRect().adjusted(-3, -3, 3, 4);
    };
    QObject::connect(c, &Controller::analysisStarted, w, qOverload<>(&QWidget::update));
    QObject::connect(c, &Controller::analysisFinished, w, qOverload<>(&QWidget::update));
    QObject::connect(c, &Controller::analysisProgress, w, [w, bandRect] { w->update(bandRect()); });
    QObject::connect(c, &Controller::analysisAnimated, w, [w, sweep, bandRect, pillRect] {
        if (!w->isVisible()) return;
        w->update(sweep ? bandRect() : pillRect());
    });
}

}  // namespace fl::ui
