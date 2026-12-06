#include "gui/timeline.h"

#include <QEasingCurve>
#include <QVariantAnimation>
#include <algorithm>
#include <cmath>

#include "gui/motion.h"

namespace fl::ui {

double TimelineModel::maxScroll() const {
    return std::max(0.0, duration_ - (width_ - margin_ - 40.0) / pps_);
}

void TimelineModel::setDuration(double s) {
    duration_ = std::max(1.0, s);
    scroll_ = std::clamp(scroll_, 0.0, maxScroll());
    emit changed();
}

void TimelineModel::setViewWidth(int px) {
    if (px == width_ || px <= 0) return;
    width_ = px;
    scroll_ = std::clamp(scroll_, 0.0, maxScroll());
    emit changed();
}

void TimelineModel::setScroll(double s) {
    stopGlide();  // the user (or a jump) takes over
    applyScroll(s);
}

void TimelineModel::stopGlide() {
    if (glide_) glide_->stop();
}

void TimelineModel::applyScroll(double s) {
    s = std::clamp(s, 0.0, maxScroll());
    if (std::abs(s - scroll_) < 1e-9) return;
    scroll_ = s;
    emit changed();
}

void TimelineModel::setPixelsPerSecond(double pps, double anchorTime) {
    stopGlide();
    pps = std::clamp(pps, 8.0, 2400.0);
    const double anchorX = xForTime(anchorTime);
    pps_ = pps;
    scroll_ = std::clamp(anchorTime - (anchorX - margin_) / pps_, 0.0, maxScroll());
    emit changed();
}

void TimelineModel::zoom(double factor, double anchorTime) { setPixelsPerSecond(pps_ * factor, anchorTime); }

void TimelineModel::fitAll() {
    stopGlide();
    pps_ = std::clamp((width_ - margin_ - 40.0) / std::max(1.0, duration_), 8.0, 2400.0);
    scroll_ = 0;
    emit changed();
}

void TimelineModel::ensureVisible(double t, bool page) {
    const double left = scroll_, right = scroll_ + (width_ - margin_ - 20.0) / pps_;
    const double span = right - left;
    if (page) {
        if (glide_ && glide_->state() == QAbstractAnimation::Running) return;  // already on its way
        // Glide a little before the playhead reaches the edge, while it is still in view.
        const double trigger = right - 0.08 * span;
        if (t >= left && t < trigger) return;
        const double target = std::clamp(t - 0.1 * span, 0.0, maxScroll());
        if (motion::enabled() && t >= left && t <= right + span && std::abs(target - scroll_) > 1e-6) {
            if (!glide_) {
                glide_ = new QVariantAnimation(this);
                glide_->setDuration(260);
                glide_->setEasingCurve(QEasingCurve::OutCubic);
                connect(glide_, &QVariantAnimation::valueChanged, this,
                        [this](const QVariant& v) { applyScroll(v.toDouble()); });
            }
            glide_->setStartValue(scroll_);
            glide_->setEndValue(target);
            glide_->start();
            return;
        }
        setScroll(t < left ? t - 0.1 * span : target);  // far away (a seek): jump
        return;
    }
    if (t >= left && t <= right) return;
    setScroll(t - 0.3 * span);
}

}  // namespace fl::ui
