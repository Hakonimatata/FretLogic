#pragma once
// Shared horizontal time axis for the waveform and tab editor (both are
// time-proportional, so they always line up with the audio).

#include <QObject>

class QVariantAnimation;

namespace fl::ui {

class TimelineModel : public QObject {
    Q_OBJECT
public:
    explicit TimelineModel(QObject* parent = nullptr) : QObject(parent) {}

    double pixelsPerSecond() const { return pps_; }
    double scrollS() const { return scroll_; }
    double durationS() const { return duration_; }
    int viewWidth() const { return width_; }
    double visibleSeconds() const { return width_ / pps_; }
    double leftMargin() const { return margin_; }  // pixels reserved left of t = 0 for labels

    // Content starts a little right of the gutter so notes at t = 0 are not clipped.
    double originX() const { return margin_ + 14.0; }
    double xForTime(double t) const { return originX() + (t - scroll_) * pps_; }
    double timeForX(double x) const { return scroll_ + (x - originX()) / pps_; }

    void setDuration(double s);
    void setViewWidth(int px);
    void setScroll(double s);
    void setPixelsPerSecond(double pps, double anchorTime);  // keeps anchorTime at the same x
    void zoom(double factor, double anchorTime);
    void fitAll();
    // page = following the playhead: when it comes near the right edge the view glides on
    // (a short animation) so the playhead lands near the left; otherwise a jump.
    void ensureVisible(double t, bool page);

signals:
    void changed();

private:
    double maxScroll() const;
    void applyScroll(double s);
    void stopGlide();
    QVariantAnimation* glide_ = nullptr;
    double pps_ = 120.0;
    double scroll_ = 0.0;
    double duration_ = 10.0;
    int width_ = 1000;
    double margin_ = 44.0;
};

}  // namespace fl::ui
