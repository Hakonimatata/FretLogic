#include "gui/sound_views.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QPainter>
#include <QPainterPath>
#include <QVariantAnimation>
#include <algorithm>
#include <cmath>

#include "gui/motion.h"
#include "gui/theme.h"

namespace fl::ui {

namespace {

QColor withAlpha(QColor c, double a) {
    c.setAlphaF(static_cast<float>(std::clamp(a, 0.0, 1.0)));
    return c;
}

QColor blend(const QColor& a, const QColor& b, double t) {
    t = std::clamp(t, 0.0, 1.0);
    return QColor::fromRgbF(static_cast<float>(a.redF() + (b.redF() - a.redF()) * t),
                            static_cast<float>(a.greenF() + (b.greenF() - a.greenF()) * t),
                            static_cast<float>(a.blueF() + (b.blueF() - a.blueF()) * t));
}

// The dark glass the curves are drawn on (both views).
void paintScreen(QPainter& p, const QRectF& r) {
    const Palette& c = colors();
    QLinearGradient g(r.topLeft(), r.bottomLeft());
    const QColor base = c.dark ? c.window.darker(118) : blend(c.window, c.surface, 0.5);
    g.setColorAt(0.0, base);
    g.setColorAt(1.0, c.dark ? base.darker(112) : base);
    p.setPen(QPen(c.border, 1.0));
    p.setBrush(g);
    p.drawRoundedRect(r.adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);
    // A faint inner shadow along the top edge, as a recessed display.
    QLinearGradient sh(r.topLeft(), r.topLeft() + QPointF(0, 6));
    sh.setColorAt(0.0, QColor(0, 0, 0, c.dark ? 70 : 22));
    sh.setColorAt(1.0, QColor(0, 0, 0, 0));
    p.setPen(Qt::NoPen);
    p.setBrush(sh);
    p.drawRoundedRect(r.adjusted(1, 1, -1, -r.height() + 7), 5, 5);
}

QFont tiny(double pt, bool bold = false) {
    QFont f = uiFont(pt, bold);
    if (bold) f.setLetterSpacing(QFont::AbsoluteSpacing, 0.8);
    return f;
}

}  // namespace

// ================================================================== EnvelopeView

EnvelopeView::EnvelopeView(QWidget* parent) : QWidget(parent) {
    setMouseTracking(true);
    setCursor(Qt::PointingHandCursor);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setToolTip(tr("One note played by the chosen guitar with this tone, on a dB scale. The line traces its "
                  "envelope: the attack up to its peak, the held part (Sustain) and the fade after note off "
                  "(Release).\nDrag in a zone to turn its knob; click to hear the note."));
}

QRectF EnvelopeView::plotRect() const { return QRectF(rect()).adjusted(1, 1, -1, -1); }

double EnvelopeView::xForTime(double t) const {
    const QRectF r = plotRect();
    const double w = r.width();
    if (t <= kAttackS) return r.left() + 0.22 * w * std::max(t, 0.0) / kAttackS;
    if (t <= kHeldS) return r.left() + 0.22 * w + 0.48 * w * (t - kAttackS) / (kHeldS - kAttackS);
    return r.left() + 0.70 * w + 0.30 * w * std::min(1.0, (t - kHeldS) / kReleaseS);
}

EnvelopeView::Zone EnvelopeView::zoneAt(double x) const {
    if (!rect().contains(QPoint(static_cast<int>(x), height() / 2))) return None;
    if (x < xForTime(kAttackS)) return Attack;
    if (x < xForTime(kHeldS)) return Sustain;
    return Release;
}

std::vector<float> EnvelopeView::columns(int n) const {
    std::vector<float> out(static_cast<size_t>(std::max(n, 0)), 0.f);
    if (mono_.empty() || n <= 0) return out;
    // Time at the left edge of column i (inverse of xForTime on a 0 ... n axis).
    auto timeAt = [&](double u) {  // u in 0 ... 1
        if (u <= 0.22) return kAttackS * u / 0.22;
        if (u <= 0.70) return kAttackS + (kHeldS - kAttackS) * (u - 0.22) / 0.48;
        return kHeldS + kReleaseS * (u - 0.70) / 0.30;
    };
    float peak = 1e-9f;
    for (float x : mono_) peak = std::max(peak, std::abs(x));
    for (int i = 0; i < n; ++i) {
        const auto a = static_cast<size_t>(timeAt(static_cast<double>(i) / n) * rate_);
        const auto b = std::max(a + 1, static_cast<size_t>(timeAt(static_cast<double>(i + 1) / n) * rate_));
        float m = 0.f;
        for (size_t k = a; k < b && k < mono_.size(); ++k) m = std::max(m, std::abs(mono_[k]));
        // dB scale: an exponential decay is a straight line, so Sustain and Release show as
        // slopes, and the quiet tail stays visible.
        const double db = 20.0 * std::log10(std::max(1e-9, static_cast<double>(m / peak)));
        out[static_cast<size_t>(i)] = static_cast<float>(std::clamp(1.0 - db / kFloorDb, 0.0, 1.0));
    }
    return out;
}

std::array<QPointF, 5> EnvelopeView::fitLine() const {
    std::array<QPointF, 5> pts{};
    if (mono_.empty()) return pts;
    float peakAbs = 1e-9f;
    for (float x : mono_) peakAbs = std::max(peakAbs, std::abs(x));
    // Peak level of a window, as 0 ... 1 on the display scale.
    auto level = [&](double t0, double t1) {
        const auto a = static_cast<size_t>(std::max(0.0, t0) * rate_);
        const auto b = std::min(mono_.size(), static_cast<size_t>(std::max(t0, t1) * rate_));
        float m = 0.f;
        for (size_t k = a; k < b; ++k) m = std::max(m, std::abs(mono_[k]));
        const double db = 20.0 * std::log10(std::max(1e-9, static_cast<double>(m / peakAbs)));
        return std::clamp(1.0 - db / kFloorDb, 0.0, 1.0);
    };
    // A straight line (on the dB scale) through the 10 ms peaks in [t0, t1] that are above
    // the floor: {level at t0, slope per second}.
    auto fit = [&](double t0, double t1, double* slope) {
        double st = 0, sl = 0, stt = 0, stl = 0;
        int n = 0;
        for (double t = t0; t + 0.01 <= t1; t += 0.01) {
            const double l = level(t, t + 0.01);
            if (l <= 0.02) continue;
            st += t;
            sl += l;
            stt += t * t;
            stl += t * l;
            ++n;
        }
        if (n < 3 || n * stt - st * st <= 0) {
            *slope = 0;
            return n ? sl / n : 0.0;
        }
        *slope = (n * stl - st * sl) / (n * stt - st * st);
        return (sl - *slope * st) / n + *slope * t0;
    };
    // Onset and attack peak (2 ms windows in the stretched attack zone).
    double tPeak = 0, lPeak = 0;
    for (double t = 0; t < kAttackS; t += 0.002) {
        const double l = level(t, t + 0.002);
        if (l > lPeak + 1e-9) lPeak = l, tPeak = t + 0.001;
    }
    pts[0] = {0.0, 0.0};
    pts[1] = {tPeak, lPeak};
    // The held part: a line from the end of the attack zone to note off.
    double slope = 0;
    const double l0 = fit(kAttackS + 0.02, kHeldS - 0.02, &slope);
    const double lA = std::clamp(l0 - slope * 0.02, 0.0, 1.0);
    const double lH = std::clamp(l0 + slope * (kHeldS - kAttackS - 0.02), 0.0, 1.0);
    pts[2] = {kAttackS, std::min(lA, lPeak)};
    pts[3] = {kHeldS, std::min(lH, pts[2].y())};
    // The release: from note off down to the floor (or the end of the view).
    double rSlope = 0;
    fit(kHeldS + 0.01, kHeldS + kReleaseS, &rSlope);
    double tEnd = kHeldS + kReleaseS, lEnd = 0.0;
    if (rSlope < -1e-6) {
        tEnd = kHeldS + pts[3].y() / -rSlope;
        if (tEnd > kHeldS + kReleaseS) {
            lEnd = pts[3].y() + rSlope * kReleaseS;
            tEnd = kHeldS + kReleaseS;
        }
    } else {  // gone at once (nothing above the floor after note off)
        tEnd = kHeldS + 0.01;
        for (double t = kHeldS; t < kHeldS + kReleaseS; t += 0.005)
            if (level(t, t + 0.005) <= 0.02) {
                tEnd = t;
                break;
            }
    }
    pts[4] = {std::max(tEnd, kHeldS + 0.005), std::clamp(lEnd, 0.0, 1.0)};
    return pts;
}

void EnvelopeView::rebuild(bool animate) {
    const int n = std::max(1, static_cast<int>(plotRect().width()) - 4);
    std::vector<float> next = columns(n);
    // The picture now (mid-morph included) is where the new one starts from.
    std::vector<float> now(next.size(), 0.f);
    if (from_.size() == next.size() && to_.size() == next.size())
        for (size_t i = 0; i < now.size(); ++i)
            now[i] = static_cast<float>(from_[i] + (to_[i] - from_[i]) * morph_);
    from_ = std::move(now);
    to_ = std::move(next);
    // The envelope line morphs with the picture.
    const std::array<QPointF, 5> nextLine = fitLine();
    if (hasLine_)
        for (size_t i = 0; i < line_.size(); ++i) lineFrom_[i] = lineFrom_[i] + (line_[i] - lineFrom_[i]) * morph_;
    else
        lineFrom_ = nextLine;
    line_ = nextLine;
    hasLine_ = !mono_.empty();
    const int ms = animate ? motion::duration(220) : 0;
    if (!anim_) {
        anim_ = new QVariantAnimation(this);
        anim_->setEasingCurve(QEasingCurve::OutCubic);
        anim_->setStartValue(0.0);
        anim_->setEndValue(1.0);
        connect(anim_, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
            morph_ = v.toDouble();
            update();
        });
    }
    anim_->stop();
    if (ms > 0 && isVisible()) {
        morph_ = 0.0;
        anim_->setDuration(ms);
        anim_->start();
    } else {
        morph_ = 1.0;
    }
    update();
}

void EnvelopeView::setNote(std::vector<float> mono, int rate) {
    const bool first = mono_.empty();
    mono_ = std::move(mono);
    rate_ = rate;
    rebuild(!first);
}

void EnvelopeView::setZoneValues(const QString& attack, const QString& sustain, const QString& release) {
    values_[0] = attack;
    values_[1] = sustain;
    values_[2] = release;
    update();
}

void EnvelopeView::resizeEvent(QResizeEvent*) {
    from_.clear();
    to_.clear();
    rebuild(false);
}

void EnvelopeView::paintEvent(QPaintEvent*) {
    const Palette& c = colors();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r = plotRect();
    paintScreen(p, r);
    p.save();
    QPainterPath clip;
    clip.addRoundedRect(r.adjusted(1, 1, -1, -1), 5, 5);
    p.setClipPath(clip);

    const double xA = xForTime(kAttackS), xS = xForTime(kHeldS);
    const QRectF zones[3] = {QRectF(r.left(), r.top(), xA - r.left(), r.height()),
                             QRectF(xA, r.top(), xS - xA, r.height()), QRectF(xS, r.top(), r.right() - xS, r.height())};
    // The zone under the mouse (or being dragged) lights up.
    const Zone lit = drag_ != None ? drag_ : hover_;
    if (lit != None) {
        p.fillRect(zones[lit], withAlpha(c.accent, drag_ != None ? 0.12 : 0.07));
    }
    // Zone borders and the note-off line.
    p.setPen(QPen(withAlpha(c.borderStrong, 0.9), 1.0, Qt::DashLine));
    p.drawLine(QPointF(xA, r.top() + 4), QPointF(xA, r.bottom() - 4));
    p.setPen(QPen(withAlpha(c.textMuted, 0.55), 1.0, Qt::DashLine));
    p.drawLine(QPointF(xS, r.top() + 4), QPointF(xS, r.bottom() - 4));

    // The note: mirrored peaks around the middle line.
    const double cy = r.center().y() + 4;
    const double half = r.height() / 2 - 14;
    p.setPen(QPen(withAlpha(c.border, 0.8), 1.0));
    p.drawLine(QPointF(r.left() + 2, cy), QPointF(r.right() - 2, cy));
    if (!to_.empty()) {
        const size_t n = to_.size();
        const bool morphing = from_.size() == n;
        auto amp = [&](size_t i) {
            const double b = to_[i];
            return morphing ? from_[i] + (b - from_[i]) * morph_ : b;
        };
        QPolygonF top, bottom;
        for (size_t i = 0; i < n; ++i) {
            const double x = r.left() + 2 + static_cast<double>(i);
            const double a = amp(i) * half;
            top << QPointF(x, cy - a);
            bottom << QPointF(x, cy + a);
        }
        QPainterPath body;
        body.addPolygon(top);
        for (auto it = bottom.crbegin(); it != bottom.crend(); ++it) body.lineTo(*it);
        body.closeSubpath();
        QLinearGradient g(0, cy - half, 0, cy + half);
        g.setColorAt(0.0, withAlpha(c.accent, 0.20));
        g.setColorAt(0.5, withAlpha(c.accent, 0.55));
        g.setColorAt(1.0, withAlpha(c.accent, 0.20));
        p.setPen(Qt::NoPen);
        p.setBrush(g);
        p.drawPath(body);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(withAlpha(c.accent, 0.75), 1.0));
        p.drawPolyline(top);
        p.setPen(QPen(withAlpha(c.accent, 0.45), 1.0));
        p.drawPolyline(bottom);
        // The clean envelope line over the sound: attack up to its peak, down to the held
        // level, the held part, and the release after note off.
        if (hasLine_) {
            QPolygonF line, mirror;
            for (size_t i = 0; i < line_.size(); ++i) {
                const QPointF q = lineFrom_[i] + (line_[i] - lineFrom_[i]) * morph_;
                const double x = xForTime(q.x()), a = std::clamp(q.y(), 0.0, 1.0) * half;
                line << QPointF(x, cy - a);
                mirror << QPointF(x, cy + a);
            }
            p.setPen(QPen(withAlpha(c.text, 0.35), 1.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPolyline(mirror);
            QPen pen(c.text, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
            p.setPen(pen);
            p.drawPolyline(line);
            // Knee points: the zone being adjusted lights its points.
            for (int i = 1; i < static_cast<int>(line.size()); ++i) {
                const Zone owner = i <= 2 ? Attack : i == 3 ? Sustain : Release;
                const bool on = owner == lit;
                p.setPen(QPen(c.text, 1.2));
                p.setBrush(on ? c.accent : c.window);
                p.drawEllipse(line[i], on ? 3.4 : 2.6, on ? 3.4 : 2.6);
            }
        }
    } else {
        p.setPen(c.textFaint);
        p.setFont(tiny(7.5));
        p.drawText(r, Qt::AlignCenter, tr("Rendering…"));
    }

    // Labels: zone names on top, values at the bottom.
    static const char* names[3] = {QT_TR_NOOP("ATTACK"), QT_TR_NOOP("SUSTAIN"), QT_TR_NOOP("RELEASE")};
    for (int z = 0; z < 3; ++z) {
        const QRectF zr = zones[z].adjusted(6, 4, -4, -4);
        p.setFont(tiny(6.6, true));
        p.setPen(z == lit ? c.accent : c.textMuted);
        p.drawText(zr, Qt::AlignLeft | Qt::AlignTop, tr(names[z]));
        p.setFont(tiny(7.4));
        p.setPen(z == lit ? c.text : c.textMuted);
        p.drawText(zr, Qt::AlignLeft | Qt::AlignBottom, values_[z]);
    }
    // Note off.
    p.setFont(tiny(6.4));
    p.setPen(c.textFaint);
    const QString off = tr("note off");
    const QFontMetricsF fm(p.font());
    p.drawText(QPointF(xS - fm.horizontalAdvance(off) - 3, r.bottom() - 5), off);
    // Play hint in the corner.
    const QPointF tip(r.right() - 10, r.top() + 9);
    QPolygonF tri({tip + QPointF(-4, -4.5), tip + QPointF(4, 0), tip + QPointF(-4, 4.5)});
    p.setPen(Qt::NoPen);
    p.setBrush(hover_ != None ? c.accent : withAlpha(c.textMuted, 0.7));
    p.drawPolygon(tri);
    p.restore();
}

void EnvelopeView::mousePressEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton) return;
    drag_ = zoneAt(e->position().x());
    press_ = last_ = e->position().toPoint();
    moved_ = false;
    update();
}

void EnvelopeView::mouseMoveEvent(QMouseEvent* e) {
    const QPoint pos = e->position().toPoint();
    if (drag_ == None) {
        const Zone z = zoneAt(pos.x());
        if (z != hover_) {
            hover_ = z;
            update();
        }
        return;
    }
    if (!moved_ && (pos - press_).manhattanLength() < 4) return;
    if (!moved_) setCursor(Qt::SizeAllCursor);
    moved_ = true;
    const QPoint d = pos - last_;
    last_ = pos;
    const double speed = (e->modifiers() & Qt::ShiftModifier) ? 0.2 : 1.0;
    emit zoneDragged(drag_, (d.x() - d.y()) / 200.0 * speed);
}

void EnvelopeView::mouseReleaseEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton) return;
    const bool click = drag_ != None && !moved_;
    drag_ = None;
    moved_ = false;
    setCursor(Qt::PointingHandCursor);
    update();
    if (click) emit auditionRequested();
}

void EnvelopeView::leaveEvent(QEvent*) {
    hover_ = None;
    update();
}

// ================================================================== ReverbView

namespace {
constexpr double kSpanS = 4.0;     // time axis 0 ... 4 s
constexpr double kWinS = 0.01;     // envelope window
constexpr double kFloorDb = -78.0;
constexpr int kIrRate = 22050;
// sqrt time axis: the pre-delay and the early part get room, the long tail still fits.
double axis(double t) { return std::sqrt(std::clamp(t / kSpanS, 0.0, 1.0)); }
}  // namespace

ReverbView::ReverbView(QWidget* parent) : QWidget(parent) {
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setToolTip(tr("The reverb's answer to a click: the dry click, the gap (pre-delay), the tail on a dB scale "
                  "(its height follows Amount) and how fast the highs die away (Damping).\n"
                  "Decay = the time the tail takes to fall 60 dB. The circles show the stereo width."));
}

void ReverbView::setSettings(const ReverbSettings& r) {
    if (!first_ && r == r_) return;
    // Start the morph from what is drawn now.
    const size_t n = full_.size();
    if (n) {
        std::vector<float> nowF(n), nowH(n);
        for (size_t i = 0; i < n; ++i) {
            const bool m = fromFull_.size() == n;
            nowF[i] = m ? static_cast<float>(fromFull_[i] + (full_[i] - fromFull_[i]) * morph_) : full_[i];
            nowH[i] = m ? static_cast<float>(fromHighs_[i] + (highs_[i] - fromHighs_[i]) * morph_) : highs_[i];
        }
        fromFull_ = std::move(nowF);
        fromHighs_ = std::move(nowH);
    }
    fromWidth_ = fromWidth_ + (width_ - fromWidth_) * morph_;
    r_ = r;
    compute();
    width_ = std::clamp(r.width, 0.0, 1.0);
    const int ms = first_ ? 0 : motion::duration(220);
    first_ = false;
    if (!anim_) {
        anim_ = new QVariantAnimation(this);
        anim_->setEasingCurve(QEasingCurve::OutCubic);
        anim_->setStartValue(0.0);
        anim_->setEndValue(1.0);
        connect(anim_, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
            morph_ = v.toDouble();
            update();
        });
    }
    anim_->stop();
    if (ms > 0 && isVisible() && fromFull_.size() == full_.size()) {
        morph_ = 0.0;
        anim_->setDuration(ms);
        anim_->start();
    } else {
        morph_ = 1.0;
        fromWidth_ = width_;
    }
    update();
}

void ReverbView::compute() {
    const size_t n = static_cast<size_t>(kSpanS / kWinS);
    full_.assign(n, static_cast<float>(kFloorDb));
    highs_.assign(n, static_cast<float>(kFloorDb));
    dryDb_ = 20.0 * std::log10(std::max(1e-6, 1.0 - 0.35 * std::clamp(r_.mix, 0.0, 1.0)));
    decayS_ = 0.0;
    if (!r_.enabled()) return;
    const std::vector<float> ir = reverbImpulseResponse(r_, kIrRate);
    const size_t frames = ir.size() / 2;
    const size_t win = static_cast<size_t>(kWinS * kIrRate);
    for (size_t w = 0; w < n; ++w) {
        double e = 0.0, h = 0.0;
        size_t count = 0;
        for (size_t i = std::max<size_t>(1, w * win); i < (w + 1) * win && i < frames; ++i, ++count) {
            const double l = ir[2 * i], rr = ir[2 * i + 1];
            const double dl = l - ir[2 * (i - 1)], dr = rr - ir[2 * (i - 1) + 1];
            e += 0.5 * (l * l + rr * rr);
            h += 0.25 * (dl * dl + dr * dr);  // first difference: the highs, about level with the rest at first
        }
        if (!count) break;
        // Peak-ish level: RMS +9 dB, so a window of tail reads near its peaks against the click.
        full_[w] = static_cast<float>(std::max(kFloorDb, 10.0 * std::log10(std::max(e / count, 1e-20)) + 9.0));
        highs_[w] = static_cast<float>(std::max(kFloorDb, 10.0 * std::log10(std::max(h / count, 1e-20)) + 9.0));
    }
    decayS_ = reverbDecayS(r_, kIrRate);
}

void ReverbView::paintEvent(QPaintEvent*) {
    const Palette& c = colors();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r = QRectF(rect()).adjusted(1, 1, -1, -1);
    paintScreen(p, r);
    p.save();
    QPainterPath clip;
    clip.addRoundedRect(r.adjusted(1, 1, -1, -1), 5, 5);
    p.setClipPath(clip);

    const QRectF plot = r.adjusted(10, 20, -10, -15);
    auto xAt = [&](double t) { return plot.left() + plot.width() * axis(t); };
    auto yAt = [&](double db) { return plot.bottom() - plot.height() * (db - kFloorDb) / -kFloorDb; };
    const bool on = r_.enabled();

    // Grid: -20/-40/-60 dB and time ticks.
    p.setFont(tiny(6.2));
    for (double db : {-20.0, -40.0, -60.0}) {
        p.setPen(QPen(withAlpha(c.border, 0.7), 1.0, Qt::DotLine));
        p.drawLine(QPointF(plot.left(), yAt(db)), QPointF(plot.right(), yAt(db)));
    }
    for (double t : {0.1, 0.5, 1.0, 2.0, 4.0}) {
        const double x = xAt(t);
        p.setPen(QPen(withAlpha(c.border, 0.7), 1.0, Qt::DotLine));
        p.drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom()));
        p.setPen(c.textFaint);
        const QString s = t < 1.0 ? QString("%1 ms").arg(std::lround(t * 1000)) : QString("%1 s").arg(t, 0, 'f', 0);
        const QRectF lr(t >= 4.0 ? x - 48 : x - 24, plot.bottom() + 1, 48, 12);
        p.drawText(lr, (t >= 4.0 ? Qt::AlignRight : Qt::AlignHCenter) | Qt::AlignVCenter, s);
    }

    const size_t n = full_.size();
    const bool morphing = fromFull_.size() == n;
    auto level = [&](const std::vector<float>& to, const std::vector<float>& from, size_t i) {
        return morphing ? from[i] + (to[i] - from[i]) * morph_ : to[i];
    };
    // The tail.
    if (n && (on || morphing)) {
        QPolygonF line, highs;
        for (size_t i = 0; i < n; ++i) {
            const double t = (static_cast<double>(i) + 0.5) * kWinS;
            line << QPointF(xAt(t), yAt(level(full_, fromFull_, i)));
            highs << QPointF(xAt(t), yAt(level(highs_, fromHighs_, i)));
        }
        QPainterPath area;
        area.moveTo(xAt(0), plot.bottom());
        for (const QPointF& pt : line) area.lineTo(pt);
        area.lineTo(plot.right(), plot.bottom());
        area.closeSubpath();
        QLinearGradient g(0, plot.top(), 0, plot.bottom());
        g.setColorAt(0.0, withAlpha(c.accent, 0.55));
        g.setColorAt(1.0, withAlpha(c.accent, 0.05));
        p.setPen(Qt::NoPen);
        p.setBrush(g);
        p.drawPath(area);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(c.accent, 1.4));
        p.drawPolyline(line);
        p.setPen(QPen(withAlpha(c.info, 0.85), 1.1, Qt::SolidLine));
        p.drawPolyline(highs);
    }
    // The dry click at 0.
    p.setPen(QPen(c.text, 2.0, Qt::SolidLine, Qt::FlatCap));
    p.drawLine(QPointF(plot.left() + 1, plot.bottom()), QPointF(plot.left() + 1, yAt(dryDb_)));

    // Readouts.
    p.setFont(tiny(6.6, true));
    p.setPen(c.textMuted);
    const QRectF head = r.adjusted(8, 4, -8, 0);
    if (on) {
        p.drawText(head, Qt::AlignLeft | Qt::AlignTop, tr("DECAY"));
        const QFontMetricsF fm(p.font());
        p.setFont(tiny(7.6, true));
        p.setPen(c.accent);
        p.drawText(head.adjusted(fm.horizontalAdvance(tr("DECAY")) + 5, -1, 0, 0), Qt::AlignLeft | Qt::AlignTop,
                   QString("%1 s").arg(decayS_, 0, 'f', decayS_ < 10 ? 1 : 0));
        if (r_.preDelayMs >= 1.0) {
            const double x0 = xAt(0), x1 = xAt(r_.preDelayMs / 1000.0);
            p.setPen(QPen(withAlpha(c.textMuted, 0.8), 1.0));
            const double y = plot.top() + 6;
            p.drawLine(QPointF(x0 + 3, y), QPointF(x1, y));
            p.drawLine(QPointF(x1, y - 3), QPointF(x1, y + 3));
        }
        // Legend for the highs line.
        p.setFont(tiny(6.2));
        p.setPen(withAlpha(c.info, 0.95));
        p.drawText(head.adjusted(0, 0, -40, 0), Qt::AlignRight | Qt::AlignTop, tr("highs"));
    } else {
        p.setFont(tiny(8.0, true));
        p.setPen(c.textFaint);
        p.drawText(r, Qt::AlignCenter, tr("OFF"));
    }
    // Stereo width: L and R circles, apart as far as the reverb is wide.
    const double w = fromWidth_ + (width_ - fromWidth_) * morph_;
    const QPointF mid(r.right() - 20, r.top() + 10);
    const double rad = 5.0, sep = 1.0 + 9.0 * w;
    p.setBrush(withAlpha(c.accent, on ? 0.30 : 0.08));
    p.setPen(QPen(on ? c.accent : c.textFaint, 1.0));
    p.drawEllipse(mid - QPointF(sep / 2, 0), rad, rad);
    p.drawEllipse(mid + QPointF(sep / 2, 0), rad, rad);
    p.restore();
}

// ================================================================== PowerButton

PowerButton::PowerButton(QWidget* parent) : QAbstractButton(parent) {
    setCheckable(true);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::TabFocus);
}

void PowerButton::enterEvent(QEnterEvent*) {
    hover_ = true;
    update();
}
void PowerButton::leaveEvent(QEvent*) {
    hover_ = false;
    update();
}

void PowerButton::paintEvent(QPaintEvent*) {
    const Palette& c = colors();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QPointF ctr = QRectF(rect()).center();
    const double rad = std::min(width(), height()) / 2.0 - 2.0;
    const bool on = isChecked();
    if (on) {  // the LED glow
        QRadialGradient glow(ctr, rad + 3);
        glow.setColorAt(0.0, withAlpha(c.accent, 0.45));
        glow.setColorAt(1.0, withAlpha(c.accent, 0.0));
        p.setPen(Qt::NoPen);
        p.setBrush(glow);
        p.drawEllipse(ctr, rad + 3, rad + 3);
    }
    QRadialGradient dome(ctr + QPointF(-rad * 0.3, -rad * 0.4), rad * 1.8);
    dome.setColorAt(0.0, c.dark ? c.raisedHover.lighter(115) : QColor(255, 255, 255));
    dome.setColorAt(1.0, c.dark ? c.raised.darker(130) : c.raisedHover);
    p.setBrush(dome);
    p.setPen(QPen(on ? c.accent : (hover_ ? c.borderHover : c.borderStrong), 1.0));
    p.drawEllipse(ctr, rad, rad);
    // Power symbol.
    const QColor ink = on ? c.accent : (hover_ ? c.text : c.textMuted);
    const double s = rad * 0.52;
    p.setPen(QPen(ink, 1.6, Qt::SolidLine, Qt::RoundCap));
    p.setBrush(Qt::NoBrush);
    p.drawArc(QRectF(ctr.x() - s, ctr.y() - s, 2 * s, 2 * s), 120 * 16, -300 * 16);
    p.drawLine(QPointF(ctr.x(), ctr.y() - s - 1.5), QPointF(ctr.x(), ctr.y() - 0.5));
}

// ================================================================== ReverbModule

ReverbModule::ReverbModule(QWidget* parent) : QFrame(parent) { setObjectName("pluginModule"); }

void ReverbModule::paintEvent(QPaintEvent*) {
    const Palette& c = colors();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    // Brushed faceplate: a vertical gradient with a lit top edge.
    QLinearGradient g(r.topLeft(), r.bottomLeft());
    if (c.dark) {
        g.setColorAt(0.0, blend(c.raised, c.text, 0.05));
        g.setColorAt(0.12, c.raised);
        g.setColorAt(1.0, blend(c.surface, c.window, 0.4));
    } else {
        g.setColorAt(0.0, QColor(255, 255, 255));
        g.setColorAt(1.0, blend(c.surface, c.panel, 0.7));
    }
    p.setPen(QPen(c.borderStrong, 1.0));
    p.setBrush(g);
    p.drawRoundedRect(r, 9, 9);
    p.setPen(QPen(QColor(255, 255, 255, c.dark ? 22 : 160), 1.0));
    p.drawLine(QPointF(r.left() + 9, r.top() + 1.5), QPointF(r.right() - 9, r.top() + 1.5));
    // Fine horizontal brushing.
    p.setPen(QPen(QColor(255, 255, 255, c.dark ? 5 : 40), 1.0));
    for (double y = r.top() + 4; y < r.bottom() - 3; y += 3) p.drawLine(QPointF(r.left() + 3, y), QPointF(r.right() - 3, y));
    // Four screws.
    for (const QPointF& s : {QPointF(r.left() + 7, r.top() + 7), QPointF(r.right() - 7, r.top() + 7),
                             QPointF(r.left() + 7, r.bottom() - 7), QPointF(r.right() - 7, r.bottom() - 7)}) {
        QRadialGradient sg(s + QPointF(-1, -1), 4.5);
        sg.setColorAt(0.0, c.dark ? c.raisedHover.lighter(140) : QColor(250, 250, 250));
        sg.setColorAt(1.0, c.dark ? c.window : c.borderStrong);
        p.setBrush(sg);
        p.setPen(QPen(c.dark ? c.window : c.borderHover, 0.8));
        p.drawEllipse(s, 3.2, 3.2);
        p.setPen(QPen(c.dark ? c.window.darker(130) : c.borderHover.darker(120), 1.0));
        p.drawLine(s + QPointF(-2, 1.4), s + QPointF(2, -1.4));
    }
}

// ================================================================== ChannelFader

namespace {
constexpr double kThumbW = 11.0;
}  // namespace

ChannelFader::ChannelFader(QWidget* parent) : QWidget(parent) {
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setCursor(Qt::PointingHandCursor);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

double ChannelFader::posForGain(double g) { return std::sqrt(std::clamp(g, 0.0, kMaxGain) / kMaxGain); }
double ChannelFader::gainForPos(double p) {
    p = std::clamp(p, 0.0, 1.0);
    return kMaxGain * p * p;
}

void ChannelFader::setGain(double g) {
    g = std::clamp(g, 0.0, kMaxGain);
    if (std::abs(g - gain_) < 1e-6) return;
    gain_ = g;
    update();
}

void ChannelFader::setRole(Role r) {
    role_ = r;
    update();
}

QColor ChannelFader::color() const {
    const Palette& c = colors();
    if (lane_ >= 0) return laneColor(lane_);
    return role_ == Role::Recording ? c.info : role_ == Role::Tab ? c.accent : c.textMuted;
}

void ChannelFader::setAudible(bool on) {
    if (on == audible_) return;
    audible_ = on;
    update();
}

void ChannelFader::pushLevel(float peak) {
    const double p = posForGain(static_cast<double>(peak));  // the meter on the fader's scale
    level_ = std::max(p, level_ - 0.035);                    // falls ~1 position unit per second at 30 Hz
    if (p >= hold_) {
        hold_ = p;
        holdFrames_ = 30;  // the peak mark stays a second, then falls
    } else if (holdFrames_ > 0) {
        --holdFrames_;
    } else {
        hold_ = std::max(level_, hold_ - 0.02);
    }
    update();
}

QRectF ChannelFader::groove() const {
    const double h = 8.0;
    return QRectF(kThumbW / 2 + 1, (height() - h) / 2.0, width() - kThumbW - 2, h);
}

double ChannelFader::posAtX(double x) const {
    const QRectF g = groove();
    return std::clamp((x - g.left()) / std::max(1.0, g.width()), 0.0, 1.0);
}

void ChannelFader::setPos(double pos) {
    const double g = gainForPos(pos);
    if (std::abs(g - gain_) < 1e-6) return;
    gain_ = g;
    update();
    emit gainChanged(gain_);
}

void ChannelFader::paintEvent(QPaintEvent*) {
    const Palette& c = colors();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF g = groove();
    // The groove, recessed.
    p.setPen(QPen(c.border, 1.0));
    p.setBrush(c.dark ? c.window.darker(125) : blend(c.window, c.surface, 0.3));
    p.drawRoundedRect(g, 3, 3);
    // Meter: the track colour up to 0 dB, red above it.
    const double unity = posForGain(1.0);
    if (level_ > 1e-4) {
        const QColor base = audible_ ? color() : c.textFaint;
        const QRectF inner = g.adjusted(1.5, 1.5, -1.5, -1.5);
        const double xL = inner.left() + inner.width() * std::min(level_, unity);
        QLinearGradient grad(inner.topLeft(), inner.topRight());
        grad.setColorAt(0.0, withAlpha(base, 0.45));
        grad.setColorAt(1.0, withAlpha(base, 0.95));
        p.setPen(Qt::NoPen);
        p.setBrush(grad);
        p.drawRoundedRect(QRectF(inner.left(), inner.top(), xL - inner.left(), inner.height()), 2, 2);
        if (level_ > unity) {
            p.setBrush(withAlpha(c.record, 0.9));
            p.drawRect(QRectF(xL, inner.top(), inner.width() * (level_ - unity), inner.height()));
        }
    }
    if (hold_ > 0.02) {
        const QRectF inner = g.adjusted(1.5, 1.5, -1.5, -1.5);
        const double x = inner.left() + inner.width() * hold_;
        p.setPen(QPen(hold_ > unity ? c.record : (audible_ ? color().lighter(130) : c.textFaint), 1.6));
        p.drawLine(QPointF(x, inner.top()), QPointF(x, inner.bottom()));
    }
    // 0 dB mark.
    const double xu = g.left() + g.width() * unity;
    p.setPen(QPen(withAlpha(c.textMuted, 0.8), 1.0));
    p.drawLine(QPointF(xu, g.top() - 3), QPointF(xu, g.top() - 1));
    p.drawLine(QPointF(xu, g.bottom() + 1), QPointF(xu, g.bottom() + 3));
    // The cap.
    const double x = g.left() + g.width() * posForGain(gain_);
    const QRectF cap(x - kThumbW / 2, (height() - 18) / 2.0, kThumbW, 18);
    QLinearGradient capGrad(cap.topLeft(), cap.bottomLeft());
    const QColor capBase = c.raised;
    capGrad.setColorAt(0.0, capBase.lighter(hover_ || dragging_ ? 125 : 112));
    capGrad.setColorAt(1.0, capBase.darker(110));
    p.setPen(QPen(hasFocus() ? c.accent : c.borderStrong, 1.0));
    p.setBrush(capGrad);
    p.drawRoundedRect(cap.adjusted(0.5, 0.5, -0.5, -0.5), 3, 3);
    p.setPen(QPen(dragging_ ? c.accent : c.text, 1.4));
    p.drawLine(QPointF(x, cap.top() + 4), QPointF(x, cap.bottom() - 4));
}

void ChannelFader::mousePressEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton) return;
    const QRectF g = groove();
    const double capX = g.left() + g.width() * posForGain(gain_);
    // On the cap: grab it where it was pressed; elsewhere: jump there.
    grabOffset_ = std::abs(e->position().x() - capX) <= kThumbW / 2 + 1 ? e->position().x() - capX : 0.0;
    dragging_ = true;
    if (grabOffset_ == 0.0) setPos(posAtX(e->position().x()));
    update();
}

void ChannelFader::mouseMoveEvent(QMouseEvent* e) {
    if (!dragging_) return;
    const double fine = (e->modifiers() & Qt::ShiftModifier) ? 0.25 : 1.0;
    if (fine < 1.0) {
        // Fine: move a quarter as far as the mouse.
        const QRectF g = groove();
        const double capX = g.left() + g.width() * posForGain(gain_);
        const double target = e->position().x() - grabOffset_;
        setPos(posAtX(capX + (target - capX) * fine));
    } else {
        setPos(posAtX(e->position().x() - grabOffset_));
    }
}

void ChannelFader::mouseReleaseEvent(QMouseEvent*) {
    dragging_ = false;
    update();
}

void ChannelFader::mouseDoubleClickEvent(QMouseEvent*) { setPos(posForGain(1.0)); }

void ChannelFader::wheelEvent(QWheelEvent* e) {
    // As every control in the side panels: the wheel only turns a fader that has focus, so
    // scrolling the panel never changes a level.
    if (!hasFocus()) {
        e->ignore();
        return;
    }
    const double step = (e->modifiers() & Qt::ShiftModifier) ? 0.005 : 0.02;
    const int d = e->angleDelta().y() != 0 ? e->angleDelta().y() : e->angleDelta().x();
    setPos(posForGain(gain_) + (d > 0 ? step : -step));
    e->accept();
}

void ChannelFader::keyPressEvent(QKeyEvent* e) {
    const double step = (e->modifiers() & Qt::ShiftModifier) ? 0.005 : 0.02;
    switch (e->key()) {
    case Qt::Key_Right:
    case Qt::Key_Up: setPos(posForGain(gain_) + step); break;
    case Qt::Key_Left:
    case Qt::Key_Down: setPos(posForGain(gain_) - step); break;
    case Qt::Key_PageUp: setPos(posForGain(gain_) + 0.1); break;
    case Qt::Key_PageDown: setPos(posForGain(gain_) - 0.1); break;
    case Qt::Key_Home: setPos(0.0); break;
    case Qt::Key_End: setPos(1.0); break;
    case Qt::Key_0: setPos(posForGain(1.0)); break;
    default: QWidget::keyPressEvent(e); return;
    }
}

void ChannelFader::enterEvent(QEnterEvent*) {
    hover_ = true;
    update();
}

void ChannelFader::leaveEvent(QEvent*) {
    hover_ = false;
    update();
}

}  // namespace fl::ui
