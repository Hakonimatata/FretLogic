#include "gui/timeline.h"

#include <algorithm>
#include <cmath>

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
    s = std::clamp(s, 0.0, maxScroll());
    if (std::abs(s - scroll_) < 1e-9) return;
    scroll_ = s;
    emit changed();
}

void TimelineModel::setPixelsPerSecond(double pps, double anchorTime) {
    pps = std::clamp(pps, 8.0, 2400.0);
    const double anchorX = xForTime(anchorTime);
    pps_ = pps;
    scroll_ = std::clamp(anchorTime - (anchorX - margin_) / pps_, 0.0, maxScroll());
    emit changed();
}

void TimelineModel::zoom(double factor, double anchorTime) { setPixelsPerSecond(pps_ * factor, anchorTime); }

void TimelineModel::fitAll() {
    pps_ = std::clamp((width_ - margin_ - 40.0) / std::max(1.0, duration_), 8.0, 2400.0);
    scroll_ = 0;
    emit changed();
}

void TimelineModel::ensureVisible(double t, bool page) {
    const double left = scroll_, right = scroll_ + (width_ - margin_ - 20.0) / pps_;
    if (t >= left && t <= right) return;
    if (page && t > right) setScroll(t - 0.1 * (right - left));
    else setScroll(t - 0.3 * (right - left));
}

}  // namespace fl::ui
