#include "gui/sound_views.h"

#include <QBoxLayout>
#include <QGuiApplication>
#include <QLabel>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QPainter>
#include <QPainterPath>
#include <QVariantAnimation>
#include <algorithm>
#include <cmath>

#include "gui/motion.h"
#include "playback/envelope_shape.h"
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

// ================================================================== AmpEnvelopeView

namespace {
constexpr double kStripH = 19.0;      // the value boxes under the picture
constexpr double kSustainShowS = 0.35; // held at the S level after the decay, before note off
constexpr double kMaxAS = 2.0, kMaxHS = 2.0, kMinDS = 0.005, kMaxDS = 8.0;

QString msText(double s) {
    if (s < 0.9995) return QString("%1 ms").arg(std::lround(s * 1000.0));
    return QString("%1 s").arg(s, 0, 'f', s < 9.95 ? 2 : 1);
}
}  // namespace

AmpEnvelopeView::AmpEnvelopeView(QWidget* parent) : QWidget(parent) {
    setMouseTracking(true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setToolTip(tr("The envelope of every note, over one note played with this sound.\n"
                  "Drag the points: A (fade in), H (hold; Ctrl+drag when it sits on A), D (fall) and S (the level\n"
                  "it falls to), R (how long the string rings after the note ends).\n"
                  "The round handles bend the attack and the fall.\n"
                  "Drag a value below up or down; double-click a point or a value for its default.\n"
                  "Click the picture to hear the note."));
}

double AmpEnvelopeView::heldFor(const ToneSettings& t) {
    const double s = (t.envAttackMs + t.envHoldMs + t.envDecayMs) / 1000.0 + kSustainShowS;
    return std::clamp(s, 0.8, 8.0);
}

void AmpEnvelopeView::setTone(const ToneSettings& t) {
    tone_ = t;
    if (frozenSpan_ <= 0) rebuildColumns();
    update();
}

void AmpEnvelopeView::setNote(std::vector<float> mono, int rate, double heldS, double releaseAtRender) {
    mono_ = std::move(mono);
    rate_ = rate;
    noteHeldS_ = heldS;
    releaseAtRender_ = std::max(1e-3, releaseAtRender);
    // The release as heard: from note off until the note is 40 dB below its level there.
    measuredReleaseS_ = 0.4;
    const size_t off = static_cast<size_t>(heldS * rate);
    if (off + 16 < mono_.size()) {
        float at = 0.f;
        for (size_t i = off > static_cast<size_t>(rate / 50) ? off - rate / 50 : 0; i < off; ++i) at = std::max(at, std::abs(mono_[i]));
        const float floor = at * 0.01f;
        size_t last = off;
        for (size_t i = off; i < mono_.size(); ++i)
            if (std::abs(mono_[i]) > floor) last = i;
        measuredReleaseS_ = std::clamp(static_cast<double>(last - off) / rate, 0.03, 8.0);
    }
    rebuildColumns();
    update();
}

QRectF AmpEnvelopeView::plotRect() const { return QRectF(rect()).adjusted(1, 1, -1, -1 - kStripH); }

double AmpEnvelopeView::releaseS() const {
    return std::clamp(measuredReleaseS_ * tone_.release / releaseAtRender_, 0.02, 12.0);
}

double AmpEnvelopeView::spanS() const {
    if (frozenSpan_ > 0) return frozenSpan_;
    return std::max(1.0, heldFor(tone_) + releaseS()) * 1.06;
}

double AmpEnvelopeView::xFor(double t) const {
    const QRectF r = plotRect().adjusted(8, 0, -8, 0);
    return r.left() + r.width() * std::max(0.0, t) / spanS();
}

double AmpEnvelopeView::yFor(double level) const {
    const QRectF r = plotRect().adjusted(0, 10, 0, -6);
    return r.bottom() - r.height() * std::clamp(level, 0.0, 1.0);
}

void AmpEnvelopeView::rebuildColumns() {
    columns_.clear();
    if (mono_.empty()) return;
    const QRectF r = plotRect();
    const int n = std::max(1, static_cast<int>(r.width()));
    columns_.assign(static_cast<size_t>(n), 0.f);
    float peak = 1e-9f;
    for (float x : mono_) peak = std::max(peak, std::abs(x));
    const double span = spanS(), x0 = xFor(0.0), x1 = xFor(span);
    for (int i = 0; i < n; ++i) {
        const double ta = (r.left() + i - x0) / (x1 - x0) * span, tb = (r.left() + i + 1 - x0) / (x1 - x0) * span;
        if (tb <= 0) continue;
        const size_t a = static_cast<size_t>(std::max(0.0, ta) * rate_), b = static_cast<size_t>(tb * rate_) + 1;
        float m = 0.f;
        for (size_t k = a; k < b && k < mono_.size(); ++k) m = std::max(m, std::abs(mono_[k]));
        columns_[static_cast<size_t>(i)] = m / peak;
    }
}

QPointF AmpEnvelopeView::pointPos(Part part) const {
    const double a = tone_.envAttackMs / 1000.0, h = tone_.envHoldMs / 1000.0, d = tone_.envDecayMs / 1000.0;
    const double held = heldFor(tone_);
    switch (part) {
    case A: return {xFor(a), yFor(1.0)};
    case H: return {xFor(a + h), yFor(1.0)};
    case D:
    case S: return {xFor(a + h + d), yFor(tone_.envSustain)};
    case R: return {xFor(held + releaseS()), yFor(0.0)};
    case AttackCurve: return {xFor(a / 2), yFor(ampEnvelopeGain(a / 2, held, tone_))};
    case DecayCurve: return {xFor(a + h + d / 2), yFor(ampEnvelopeGain(a + h + d / 2, held, tone_))};
    default: return {};
    }
}

QRectF AmpEnvelopeView::valueRect(Part part) const {
    if (part < A || part > R) return {};
    const QRectF strip(1, height() - kStripH, width() - 2, kStripH - 1);
    const double w = strip.width() / 5.0;
    return QRectF(strip.left() + w * part, strip.top(), w, strip.height()).adjusted(1, 2, -1, 0);
}

AmpEnvelopeView::Part AmpEnvelopeView::partAt(QPointF pos) const {
    for (int p = A; p <= R; ++p)
        if (valueRect(static_cast<Part>(p)).contains(pos)) return static_cast<Part>(p);
    if (!plotRect().contains(pos)) return None;
    // The nearest point within reach; the points win over the curve handles. With no hold the H
    // point sits on the A point: A wins, Ctrl+drag pulls the hold out instead.
    const bool holdFirst = QGuiApplication::keyboardModifiers() & Qt::ControlModifier;
    Part best = None;
    double bestD = 9.0;
    for (Part p : {R, D, holdFirst ? H : A, holdFirst ? A : H, AttackCurve, DecayCurve}) {
        if (p == AttackCurve && tone_.envAttackMs < 8.0) continue;  // no room for it
        if (p == DecayCurve && tone_.envSustain > 0.995) continue;   // a flat line: nothing to bend
        const double dist = QLineF(pos, pointPos(p)).length() + (p >= AttackCurve ? 2.0 : 0.0);
        if (dist < bestD) {
            bestD = dist;
            best = p;
        }
    }
    return best;
}

double AmpEnvelopeView::position(Part part) const {
    switch (part) {
    case A: return std::sqrt(tone_.envAttackMs / (kMaxAS * 1000.0));
    case H: return std::sqrt(tone_.envHoldMs / (kMaxHS * 1000.0));
    case D: return std::log(tone_.envDecayMs / (kMinDS * 1000.0)) / std::log(kMaxDS / kMinDS);
    case S: return tone_.envSustain;
    case R: return (std::log2(std::max(tone_.release, 1e-3)) + 2.0) / 4.0;
    default: return 0.0;
    }
}

void AmpEnvelopeView::setPosition(Part part, double pos) {
    pos = std::clamp(pos, 0.0, 1.0);
    switch (part) {
    case A: tone_.envAttackMs = pos * pos * kMaxAS * 1000.0; break;
    case H: tone_.envHoldMs = pos * pos * kMaxHS * 1000.0; break;
    case D: tone_.envDecayMs = kMinDS * 1000.0 * std::pow(kMaxDS / kMinDS, pos); break;
    case S: tone_.envSustain = pos; break;
    case R: tone_.release = std::pow(2.0, pos * 4.0 - 2.0); break;
    default: break;
    }
}

void AmpEnvelopeView::resetPart(Part part) {
    const ToneSettings d;
    switch (part) {
    case A: tone_.envAttackMs = d.envAttackMs; break;
    case H: tone_.envHoldMs = d.envHoldMs; break;
    case D: tone_.envDecayMs = d.envDecayMs; tone_.envSustain = d.envSustain; break;
    case S: tone_.envSustain = d.envSustain; break;
    case R: tone_.release = d.release; break;
    case AttackCurve: tone_.envAttackCurve = 0; break;
    case DecayCurve: tone_.envDecayCurve = 0; break;
    default: return;
    }
    update();
    emit edited(tone_);
}

QString AmpEnvelopeView::valueText(Part part) const {
    switch (part) {
    case A: return msText(tone_.envAttackMs / 1000.0);
    case H: return msText(tone_.envHoldMs / 1000.0);
    case D: return msText(tone_.envDecayMs / 1000.0);
    case S: return tone_.envSustain >= 0.995 ? QStringLiteral("100 %")
                                             : QString("%1 dB").arg(20.0 * std::log10(std::max(1e-3, tone_.envSustain)), 0, 'f', 1);
    case R: return msText(releaseS());
    default: return {};
    }
}

void AmpEnvelopeView::paintEvent(QPaintEvent*) {
    const Palette& c = colors();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r = plotRect();
    paintScreen(p, r);
    p.save();
    QPainterPath clip;
    clip.addRoundedRect(r.adjusted(1, 1, -1, -1), 5, 5);
    p.setClipPath(clip);
    // A faint grid: quarter levels and the note-off line.
    p.setPen(QPen(withAlpha(c.border, 0.7), 1.0));
    for (double l : {0.25, 0.5, 0.75}) p.drawLine(QPointF(r.left() + 2, yFor(l)), QPointF(r.right() - 2, yFor(l)));
    const double held = heldFor(tone_), xOff = xFor(held);
    p.setPen(QPen(withAlpha(c.textMuted, 0.55), 1.0, Qt::DashLine));
    p.drawLine(QPointF(xOff, r.top() + 4), QPointF(xOff, r.bottom() - 4));

    // The note under the curve (peaks, linear), dim.
    if (!columns_.empty() && frozenSpan_ <= 0) {
        QPolygonF poly;
        poly << QPointF(r.left(), yFor(0));
        for (size_t i = 0; i < columns_.size(); ++i) poly << QPointF(r.left() + static_cast<double>(i), yFor(columns_[i]));
        poly << QPointF(r.left() + static_cast<double>(columns_.size()), yFor(0));
        p.setPen(Qt::NoPen);
        p.setBrush(withAlpha(c.accent, 0.16));
        p.drawPolygon(poly);
    }

    // The envelope: A, H, D to S, held to note off, then the release.
    QPolygonF line;
    const double relS = releaseS();
    const int steps = 160;
    for (int i = 0; i <= steps; ++i) {
        const double t = held * i / steps;
        line << QPointF(xFor(t), yFor(ampEnvelopeGain(t, held, tone_)));
    }
    const double atOff = ampEnvelopeGain(held, held, tone_);
    for (int i = 1; i <= 40; ++i) {
        const double u = i / 40.0;
        const double fall = (std::exp(-5.0 * u) - std::exp(-5.0)) / (1.0 - std::exp(-5.0));
        line << QPointF(xFor(held + relS * u), yFor(atOff * fall));
    }
    QPolygonF fill = line;
    fill << QPointF(line.back().x(), yFor(0)) << QPointF(xFor(0), yFor(0));
    QLinearGradient g(0, yFor(1), 0, yFor(0));
    g.setColorAt(0.0, withAlpha(c.accent, 0.30));
    g.setColorAt(1.0, withAlpha(c.accent, 0.04));
    p.setPen(Qt::NoPen);
    p.setBrush(g);
    p.drawPolygon(fill);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(c.accent, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPolyline(line);

    // Points (filled) and curve handles (rings).
    const Part lit = drag_ != None ? drag_ : hover_;
    for (Part part : {AttackCurve, DecayCurve, A, H, D, R}) {
        if (part == AttackCurve && tone_.envAttackMs < 8.0) continue;
        if (part == DecayCurve && tone_.envSustain > 0.995) continue;
        const QPointF q = pointPos(part);
        const bool on = part == lit || (part == D && lit == S);
        if (part >= AttackCurve) {
            p.setPen(QPen(on ? c.accent : withAlpha(c.text, 0.7), 1.3));
            p.setBrush(c.window);
            p.drawEllipse(q, on ? 3.6 : 2.8, on ? 3.6 : 2.8);
        } else {
            p.setPen(QPen(c.text, 1.2));
            p.setBrush(on ? c.accent : c.text);
            p.drawEllipse(q, on ? 4.2 : 3.3, on ? 4.2 : 3.3);
        }
    }
    if (mono_.empty()) {
        p.setPen(c.textFaint);
        p.setFont(tiny(7.5));
        p.drawText(r.adjusted(0, 0, -8, -4), Qt::AlignRight | Qt::AlignBottom, tr("Rendering…"));
    }
    // Play hint in the corner.
    const QPointF tip(r.right() - 10, r.top() + 9);
    QPolygonF tri({tip + QPointF(-4, -4.5), tip + QPointF(4, 0), tip + QPointF(-4, 4.5)});
    p.setPen(Qt::NoPen);
    p.setBrush(underMouse() && hover_ == None ? c.accent : withAlpha(c.textMuted, 0.7));
    p.drawPolygon(tri);
    p.restore();

    // The values: A H D S R, each a small box to drag.
    static const char* names[5] = {"A", "H", "D", "S", "R"};
    for (int i = A; i <= R; ++i) {
        const QRectF vr = valueRect(static_cast<Part>(i));
        const bool on = lit == i || (i == D && lit == DecayCurve) || (i == A && lit == AttackCurve);
        p.setPen(QPen(on ? c.accent : c.border, 1.0));
        p.setBrush(on ? withAlpha(c.accent, 0.10) : withAlpha(c.surface, 0.6));
        p.drawRoundedRect(vr.adjusted(0.5, 0.5, -0.5, -0.5), 3, 3);
        p.setFont(tiny(6.6, true));
        p.setPen(on ? c.accent : c.textMuted);
        p.drawText(vr.adjusted(4, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, QString::fromLatin1(names[i]));
        p.setFont(tiny(7.2));
        p.setPen(on ? c.text : c.textMuted);
        p.drawText(vr.adjusted(0, 0, -4, 0), Qt::AlignRight | Qt::AlignVCenter, valueText(static_cast<Part>(i)));
    }
}

void AmpEnvelopeView::mousePressEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton) return;
    press_ = last_ = e->position();
    moved_ = false;
    drag_ = partAt(e->position());
    dragValue_ = drag_ != None && valueRect(drag_).contains(e->position());
    if (drag_ != None) frozenSpan_ = spanS();  // the picture holds still under the mouse
    update();
}

void AmpEnvelopeView::mouseMoveEvent(QMouseEvent* e) {
    const QPointF pos = e->position();
    if (drag_ == None) {
        const Part p = partAt(pos);
        if (p != hover_) {
            hover_ = p;
            setCursor(p == None ? (plotRect().contains(pos) ? Qt::PointingHandCursor : Qt::ArrowCursor)
                      : p >= A && valueRect(p).contains(pos) ? Qt::SizeVerCursor
                      : p >= AttackCurve || p == S         ? Qt::SizeVerCursor
                      : p == D                             ? Qt::SizeAllCursor
                                                           : Qt::SizeHorCursor);
        }
        update();
        return;
    }
    if (!moved_ && (pos - press_).manhattanLength() < 3) return;
    moved_ = true;
    const QPointF d = pos - last_;
    last_ = pos;
    const double fine = (e->modifiers() & Qt::ShiftModifier) ? 0.2 : 1.0;
    if (dragValue_) {
        setPosition(drag_, position(drag_) - d.y() / 140.0 * fine);
    } else {
        const QRectF r = plotRect().adjusted(8, 0, -8, 0);
        const double t = std::max(0.0, (pos.x() - r.left()) / r.width() * spanS());
        const double a = tone_.envAttackMs / 1000.0, h = tone_.envHoldMs / 1000.0;
        switch (drag_) {
        case A: tone_.envAttackMs = std::clamp(t, 0.0, kMaxAS) * 1000.0; break;
        case H: tone_.envHoldMs = std::clamp(t - a, 0.0, kMaxHS) * 1000.0; break;
        case D: {
            tone_.envDecayMs = std::clamp(t - a - h, kMinDS, kMaxDS) * 1000.0;
            const QRectF lv = plotRect().adjusted(0, 10, 0, -6);
            tone_.envSustain = std::clamp((lv.bottom() - pos.y()) / lv.height(), 0.0, 1.0);
            break;
        }
        case R: {
            const double want = std::max(0.02, t - heldFor(tone_));
            tone_.release = std::clamp(tone_.release * want / releaseS(), 0.25, 4.0);
            break;
        }
        case AttackCurve: tone_.envAttackCurve = std::clamp(tone_.envAttackCurve - d.y() / 50.0 * fine, -1.0, 1.0); break;
        case DecayCurve: tone_.envDecayCurve = std::clamp(tone_.envDecayCurve + d.y() / 50.0 * fine, -1.0, 1.0); break;
        default: break;
        }
    }
    update();
    emit edited(tone_);
}

void AmpEnvelopeView::mouseReleaseEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton) return;
    const bool click = !moved_ && drag_ == None && plotRect().contains(e->position());
    drag_ = None;
    moved_ = false;
    frozenSpan_ = 0.0;  // fit the picture to the new envelope
    rebuildColumns();
    update();
    if (click) emit auditionRequested();
}

void AmpEnvelopeView::mouseDoubleClickEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton) return;
    const Part p = partAt(e->position());
    if (p == None) return;
    resetPart(p);
    frozenSpan_ = 0.0;
    rebuildColumns();
}

void AmpEnvelopeView::leaveEvent(QEvent*) {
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

PluginModule::PluginModule(Kind kind, QWidget* parent) : QFrame(parent), kind_(kind) { setObjectName("pluginModule"); }

double PluginModule::shade(Kind k) {
    // Neutral steps, alternating down the panel: Mix darkest (a console strip), Guitar lightest.
    switch (k) {
        case Kind::Mix: return -0.045;
        case Kind::Guitar: return 0.03;
        case Kind::Effects: return -0.02;
        case Kind::Reverb: return 0.01;
    }
    return 0.0;
}

QHBoxLayout* PluginModule::addHeader(QBoxLayout* into, const QString& title, const QString& sub, QWidget* lead) {
    auto* head = new QHBoxLayout;
    head->setSpacing(6);
    if (lead) head->addWidget(lead);
    auto* titles = new QVBoxLayout;
    titles->setSpacing(0);
    auto* tl = new QLabel(title.toUpper());
    tl->setObjectName("pluginTitle");
    titles->addWidget(tl);
    if (!sub.isEmpty()) {
        auto* sl = new QLabel(sub);
        sl->setObjectName("pluginSub");
        titles->addWidget(sl);
    }
    head->addLayout(titles);
    head->addStretch(1);
    into->addLayout(head);
    return head;
}

void PluginModule::paintEvent(QPaintEvent*) {
    const Palette& c = colors();
    // Lighter steps blend toward the text colour, darker toward the window: no hue of their own.
    const double step = shade(kind_);
    const QColor toward = step > 0 ? (c.dark ? c.text : QColor(255, 255, 255)) : (c.dark ? c.window : c.borderStrong);
    const double a = std::abs(step);
    auto face = [&](const QColor& base) { return blend(base, toward, a); };
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    // Brushed faceplate: a vertical gradient in the group's shade with a lit top edge.
    QLinearGradient g(r.topLeft(), r.bottomLeft());
    if (c.dark) {
        g.setColorAt(0.0, face(blend(c.raised, c.text, 0.05)));
        g.setColorAt(0.12, face(c.raised));
        g.setColorAt(1.0, face(blend(c.surface, c.window, 0.4)));
    } else {
        g.setColorAt(0.0, face(QColor(255, 255, 255)));
        g.setColorAt(1.0, face(blend(c.surface, c.panel, 0.7)));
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
