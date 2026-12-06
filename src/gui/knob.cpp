#include "gui/knob.h"

#include <QCursor>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QVariantAnimation>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

#include "gui/motion.h"
#include "gui/theme.h"

namespace fl::ui {

namespace {

constexpr double kStartDeg = 225.0;  // the arc runs clockwise from lower left ...
constexpr double kSpanDeg = 270.0;   // ... to lower right
constexpr double kDragPx = 220.0;    // a drag this long sweeps the whole range

QColor mixColor(const QColor& a, const QColor& b, double t) {
    t = std::clamp(t, 0.0, 1.0);
    return QColor::fromRgbF(static_cast<float>(a.redF() + (b.redF() - a.redF()) * t),
                            static_cast<float>(a.greenF() + (b.greenF() - a.greenF()) * t),
                            static_cast<float>(a.blueF() + (b.blueF() - a.blueF()) * t),
                            static_cast<float>(a.alphaF() + (b.alphaF() - a.alphaF()) * t));
}

QPointF polar(const QPointF& c, double r, double deg) {
    const double a = deg * M_PI / 180.0;
    return {c.x() + r * std::cos(a), c.y() - r * std::sin(a)};
}

}  // namespace

Knob::Knob(const QString& name, double lo, double hi, double defaultValue, QWidget* parent)
    : QWidget(parent), name_(name), lo_(lo), hi_(hi), default_(defaultValue), value_(defaultValue), shown_(defaultValue) {
    setFocusPolicy(Qt::StrongFocus);
    setAccessibleName(name);
    setAttribute(Qt::WA_Hover);
    setCursor(Qt::SizeVerCursor);
    format_ = [](double v) { return QString("%1 %").arg(std::lround(v * 100)); };
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
}

void Knob::setFormatter(std::function<QString(double)> f) {
    format_ = std::move(f);
    updateGeometry();
    update();
}

void Knob::setBipolar(bool on) {
    bipolar_ = on;
    update();
}

void Knob::setDiameter(int px) {
    diameter_ = px;
    updateGeometry();
    update();
}

QString Knob::valueText() const { return format_ ? format_(value_) : QString::number(value_); }

QSize Knob::sizeHint() const {
    QFont small = font();
    small.setPointSizeF(7.8);
    const QFontMetrics fm(small);
    const int w = std::max({diameter_ + 8, fm.horizontalAdvance(name_) + 6, fm.horizontalAdvance("100 ms") + 6});
    return {w, diameter_ + 6 + 2 * fm.height()};
}

QRectF Knob::dialRect() const {
    const double d = diameter_;
    return {(width() - d) / 2.0, 2.0, d, d};
}

void Knob::setValue(double v, bool animate) {
    v = std::clamp(v, lo_, hi_);
    const bool same = std::abs(v - value_) < 1e-12;
    value_ = v;
    if (glide_) glide_->stop();
    const int ms = motion::duration(200);
    if (animate && ms > 0 && !same && isVisible()) {
        if (!glide_) {
            glide_ = new QVariantAnimation(this);
            glide_->setEasingCurve(QEasingCurve::OutCubic);
            connect(glide_, &QVariantAnimation::valueChanged, this, [this](const QVariant& x) {
                shown_ = x.toDouble();
                update();
            });
        }
        glide_->setDuration(ms);
        glide_->setStartValue(shown_);
        glide_->setEndValue(v);
        glide_->start();
    } else {
        shown_ = v;
    }
    update();
}

void Knob::userSet(double v) {
    v = std::clamp(v, lo_, hi_);
    if (glide_) glide_->stop();
    shown_ = v;
    if (std::abs(v - value_) < 1e-12) {
        update();
        return;
    }
    value_ = v;
    update();
    emit valueChanged(value_);
}

void Knob::nudge(double f) { userSet(value_ + f * (hi_ - lo_)); }

void Knob::animateHover(bool in) {
    if (!hoverAnim_) {
        hoverAnim_ = new QVariantAnimation(this);
        hoverAnim_->setEasingCurve(QEasingCurve::OutQuad);
        connect(hoverAnim_, &QVariantAnimation::valueChanged, this, [this](const QVariant& x) {
            hover_ = x.toDouble();
            update();
        });
    }
    const double target = in ? 1.0 : 0.0;
    const int ms = motion::duration(in ? 140 : 260);
    hoverAnim_->stop();
    if (ms == 0) {
        hover_ = target;
        update();
        return;
    }
    hoverAnim_->setDuration(ms);
    hoverAnim_->setStartValue(hover_);
    hoverAnim_->setEndValue(target);
    hoverAnim_->start();
}

void Knob::paintEvent(QPaintEvent*) {
    const Palette& c = colors();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const bool on = isEnabled();
    const QRectF dial = dialRect();
    const QPointF ctr = dial.center();
    const double rArc = dial.width() / 2.0 - 2.5;
    const double hot = dragging_ ? 1.0 : hover_;

    // Track and value arcs.
    const QRectF arcRect(ctr.x() - rArc, ctr.y() - rArc, 2 * rArc, 2 * rArc);
    const QColor groove = c.dark ? c.raised.lighter(118) : c.border;
    p.setPen(QPen(groove, 3.2, Qt::SolidLine, Qt::RoundCap));
    p.drawArc(arcRect, static_cast<int>(kStartDeg * 16), static_cast<int>(-kSpanDeg * 16));
    const double f = fraction(shown_);
    const double from = bipolar_ ? 0.5 : 0.0;
    const double a0 = kStartDeg - kSpanDeg * from, a1 = kStartDeg - kSpanDeg * f;
    const QColor accent = on ? (hasFocus() ? c.accentHover : c.accent) : c.textFaint;
    if (std::abs(a1 - a0) > 0.5) {
        if (on && hot > 0.01) {  // soft glow under the lit arc
            QColor glow = c.accent;
            glow.setAlphaF(static_cast<float>(0.22 * hot));
            p.setPen(QPen(glow, 8.0, Qt::SolidLine, Qt::RoundCap));
            p.drawArc(arcRect, static_cast<int>(a0 * 16), static_cast<int>((a1 - a0) * 16));
        }
        p.setPen(QPen(accent, 3.2, Qt::SolidLine, Qt::RoundCap));
        p.drawArc(arcRect, static_cast<int>(a0 * 16), static_cast<int>((a1 - a0) * 16));
    } else if (bipolar_) {  // at the centre: a dot marks it
        p.setPen(Qt::NoPen);
        p.setBrush(accent);
        p.drawEllipse(polar(ctr, rArc, 90.0), 2.0, 2.0);
    }

    // The cap: a soft shadow, a lit dome, a rim.
    const double rCap = rArc - 6.0;
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, c.dark ? 90 : 30));
    p.drawEllipse(ctr + QPointF(0, 1.6), rCap + 0.6, rCap + 0.6);
    QRadialGradient dome(ctr + QPointF(-rCap * 0.35, -rCap * 0.45), rCap * 1.7);
    const QColor capBase = c.dark ? c.raised : c.raised;
    const QColor capLight = c.dark ? mixColor(c.raisedHover, c.text, 0.10) : QColor(255, 255, 255);
    const QColor capDark = c.dark ? c.raised.darker(135) : c.raisedHover.darker(108);
    dome.setColorAt(0.0, mixColor(capLight, c.accent, 0.10 * hot));
    dome.setColorAt(0.45, capBase);
    dome.setColorAt(1.0, capDark);
    p.setBrush(dome);
    p.setPen(QPen(mixColor(c.borderStrong, c.accent, 0.45 * hot), 1.0));
    p.drawEllipse(ctr, rCap, rCap);

    // Pointer.
    const double ang = kStartDeg - kSpanDeg * f;
    const QColor pointer = on ? mixColor(c.text, c.accent, hot) : c.textFaint;
    p.setPen(QPen(pointer, 2.2, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(polar(ctr, rCap * 0.30, ang), polar(ctr, rCap * 0.86, ang));

    // Name and value.
    QFont small = font();
    small.setPointSizeF(7.8);
    p.setFont(small);
    const QFontMetrics fm(small);
    const double y = dial.bottom() + 3;
    p.setPen(on ? c.textMuted : c.textFaint);
    p.drawText(QRectF(0, y, width(), fm.height()), Qt::AlignHCenter | Qt::AlignVCenter, name_);
    small.setWeight(QFont::DemiBold);
    p.setFont(small);
    p.setPen(on ? mixColor(c.text, c.accent, hot) : c.textFaint);
    p.drawText(QRectF(0, y + fm.height(), width(), fm.height()), Qt::AlignHCenter | Qt::AlignVCenter,
               format_ ? format_(dragging_ ? value_ : shown_) : QString());
}

void Knob::mousePressEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton) return QWidget::mousePressEvent(e);
    setFocus(Qt::MouseFocusReason);
    if (e->modifiers() & Qt::ControlModifier) {
        if (std::abs(value_ - default_) > 1e-12) {
            setValue(default_, true);
            emit valueChanged(value_);
        }
        emit dragFinished();
        return;
    }
    dragging_ = true;
    anchor_ = e->globalPosition().toPoint();
    pressLocal_ = e->position().toPoint();
    dragAcc_ = value_;
    if (e->spontaneous()) setCursor(Qt::BlankCursor);
    update();
}

void Knob::mouseMoveEvent(QMouseEvent* e) {
    if (!dragging_) return;
    const QPoint g = e->globalPosition().toPoint();
    const QPoint d = g - anchor_;
    if (d.isNull()) return;
    const double speed = (e->modifiers() & Qt::ShiftModifier) ? 0.2 : 1.0;
    dragAcc_ = std::clamp(dragAcc_ + (d.x() - d.y()) / kDragPx * speed * (hi_ - lo_), lo_, hi_);
    userSet(dragAcc_);
    // Hold the (hidden) pointer where the drag began: endless travel. Synthetic events
    // (smoke tests) move nothing on screen.
    if (e->spontaneous()) QCursor::setPos(anchor_);
    else anchor_ = g;
}

void Knob::mouseReleaseEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton || !dragging_) return QWidget::mouseReleaseEvent(e);
    dragging_ = false;
    setCursor(Qt::SizeVerCursor);
    update();
    emit dragFinished();
}

void Knob::mouseDoubleClickEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton) return;
    dragging_ = false;
    setCursor(Qt::SizeVerCursor);
    if (std::abs(value_ - default_) > 1e-12) {
        setValue(default_, true);  // the value is set at once; the drawn knob glides back
        emit valueChanged(value_);
    }
    emit dragFinished();
}

void Knob::wheelEvent(QWheelEvent* e) {
    if (!hasFocus()) {
        e->ignore();  // goes on to the panel's scroll area
        return;
    }
    const double notches = e->angleDelta().y() / 120.0;
    const double step = (e->modifiers() & Qt::ShiftModifier) ? 0.005 : 0.02;
    nudge(notches * step);
    emit dragFinished();
    e->accept();
}

void Knob::keyPressEvent(QKeyEvent* e) {
    const bool fine = e->modifiers() & Qt::ShiftModifier;
    const double step = fine ? 0.002 : 0.01;
    switch (e->key()) {
    case Qt::Key_Up:
    case Qt::Key_Right: nudge(step); break;
    case Qt::Key_Down:
    case Qt::Key_Left: nudge(-step); break;
    case Qt::Key_PageUp: nudge(0.1); break;
    case Qt::Key_PageDown: nudge(-0.1); break;
    case Qt::Key_Home: userSet(lo_); break;
    case Qt::Key_End: userSet(hi_); break;
    case Qt::Key_Delete:
    case Qt::Key_Backspace: userSet(default_); break;
    default: return QWidget::keyPressEvent(e);
    }
    emit dragFinished();
}

void Knob::enterEvent(QEnterEvent*) { animateHover(true); }
void Knob::leaveEvent(QEvent*) {
    if (!hasFocus()) animateHover(false);
}
void Knob::focusInEvent(QFocusEvent*) { update(); }
void Knob::focusOutEvent(QFocusEvent*) {
    if (!underMouse()) animateHover(false);
    update();
}

}  // namespace fl::ui
