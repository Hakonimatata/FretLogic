#pragma once

#include <QWidget>
class QMenu;
#include <optional>

#include "core/project.h"

class QPainter;

namespace fl::ui {

class Controller;
class TimelineModel;

// Ruler (bars/beats) above the audio lanes. Each lane holds audio clips (the recording,
// recorded takes), drawn with a header strip and their waveform, like a DAW playlist:
//   ruler: click to seek, drag to scrub; drag the playhead anywhere to scrub; drag the
//     bar-1 flag to move the downbeat (bar 1)
//   clip header: drag to move the clip (also to another lane, or below the last lane
//     for a new one; snaps to the grid, Alt = free). Clips never overlap on a lane: a
//     clip stops flush against its neighbour, or jumps past it once dragged far enough
//   clip edges: drag to trim (up to the neighbouring clip)
//   left button elsewhere: click or drag to seek and scrub (and select the clip)
//   right button: drag to mark a range (the loop range); a click opens the menu
//   middle button: drag to pan
//   S = split at the playhead, Del = delete the selected clip, M = mute it,
//   Esc = clear the loop range, Ctrl+wheel = zoom, wheel = scroll.
class WaveformView : public QWidget {
    Q_OBJECT
public:
    WaveformView(Controller* controller, TimelineModel* timeline, QWidget* parent = nullptr);
    QSize sizeHint() const override { return {800, 150}; }
    QSize minimumSizeHint() const override { return {200, 90}; }
    QPointF armCenter(int lane) const;  // the record-arm ring in the lane gutter

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;
    void laneMenu(QMenu& m, int lane);  // analyse, mute, reference only, rename
    void keyPressEvent(QKeyEvent*) override;

private:
    enum class Part { None, Header, Body, LeftEdge, RightEdge };
    struct Hit {
        std::optional<AudioClip> clip;
        Part part = Part::None;
    };
    enum class ClipDrag { None, Move, TrimLeft, TrimRight };

    double snap(double t, bool force) const;
    bool nearPlayhead(double x) const;
    int nearLoopEdge(double x) const;  // -1 / 1: within reach of the loop range's start / end
    int loopEdge_ = 0;                  // dragging that edge
    int lanesShown() const;  // lanes + one empty lane while moving a clip or recording to a new lane
    bool recordsNewLane() const;
    void paintLiveTake(QPainter& p, const QRect& dirty);  // the take growing while recording
    QRect liveTakeRect() const;
    QRect lastLiveRect_;
    double laneHeight() const;
    double laneTop(int lane) const;
    int laneAt(double y) const;
    QRectF clipRect(const AudioClip& c) const;
    Hit hitTest(QPointF pos) const;
    void paintClip(QPainter& p, const AudioClip& c, const QRect& dirty, float norm, bool dragged);

    Controller* c_;
    TimelineModel* tl_;
    std::optional<double> dragStart_;
    bool dragging_ = false;
    bool scrubbing_ = false;  // dragging the playhead (or anywhere in the ruler)
    double lastPlayheadX_ = -1;

    ClipDrag clipDrag_ = ClipDrag::None;
    AudioClip dragOrigin_, dragPreview_;
    double dragGrabT_ = 0.0;
    bool clipMoved_ = false;
    bool suppressMenu_ = false;  // a right-drag marked a range: skip the menu on release
    bool panning_ = false;       // middle button: drag to pan
    double panScrollS_ = 0, panX_ = 0;
    std::optional<double> bar1Drag_;  // dragging the bar-1 marker in the ruler: its new time
    double bar1X() const;
    bool nearBar1(QPointF pos) const;
};

// Shared painting helper: beat/bar grid lines and bar numbers for a time-proportional view.
void paintBeatGrid(QPainter& p, const TimelineModel& tl, const Controller& c, const QRect& area,
                   bool labels);

}  // namespace fl::ui
