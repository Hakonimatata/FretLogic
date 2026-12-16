#pragma once

#include <QWidget>
class QMenu;
class QVariantAnimation;
#include <optional>
#include <set>

#include "core/project.h"

class QPainter;

namespace fl::ui {

class Controller;
class TimelineModel;

// Ruler (bars/beats) above the audio lanes. Each lane holds audio clips (the recording,
// recorded takes), drawn with a header strip and their waveform, like a DAW playlist:
//   ruler: click to seek, drag to scrub; drag the playhead anywhere to scrub; drag the
//     bar-1 flag to move the downbeat (bar 1), the other numbered flags to move them
//     (right-click one: play from it, rename, delete; app/flags.h)
//   clip header: drag to move the clip (also to another lane, or below the last lane
//     for a new one; snaps to the grid, Alt = free). Clips never overlap on a lane: a
//     clip stops flush against its neighbour, or jumps past it once dragged far enough
//   clip edges: drag to trim (up to the neighbouring clip)
//   clip audio: double-click to add a warp marker (on a marker: remove it); drag a marker
//     to stretch the audio on each side (app/warp.h; snaps to the grid, Alt = free)
//   left button elsewhere: click or drag to seek and scrub (and select the clip)
//   right button: drag to mark a range (the loop range); a click opens the menu
//   middle button: drag to pan
//   lane gutter: the green switch mutes the lane (drag over several to set them all, as in
//     FL Studio); right-click or Ctrl+click it to solo the lane (again: every lane heard);
//     the ring arms the lane for recording; a click elsewhere selects the lane
//   S = split at the playhead, Del = delete the selected clip, M = mute it,
//   Ctrl+C / X / V / D = copy, cut, paste (at the playhead) and duplicate the selected clip,
//   Esc = clear the loop range, Ctrl+wheel = zoom, wheel = scroll.
class WaveformView : public QWidget {
    Q_OBJECT
public:
    WaveformView(Controller* controller, TimelineModel* timeline, QWidget* parent = nullptr);
    QSize sizeHint() const override { return {800, 150}; }
    // Tall enough for every lane at its smallest (up to five), so a new lane (a loop pass)
    // is not below the panel's edge.
    QSize minimumSizeHint() const override;
    QPointF armCenter(int lane) const;  // the record-arm ring in the lane gutter
    QPointF muteCenter(int lane) const;  // the lane's mute switch (green while heard)
    double extraRowHeight() const { return extraRowH(); }  // the "+" row under the lanes (smoke tests)
    double laneRowHeight() const { return laneHeight(); }
    QRectF clipBox(const AudioClip& c) const { return clipRect(c); }  // smoke tests

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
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
    enum class ClipDrag { None, Move, TrimLeft, TrimRight, Warp };

    double snap(double t, bool force) const;
    bool nearPlayhead(double x) const;
    int nearLoopEdge(double x) const;  // -1 / 1: within reach of the loop range's start / end
    int loopEdge_ = 0;                  // dragging that edge
    int lanesShown() const;  // lanes + the extra row (see extraRowH) while it shows
    // The extra row under the lanes: a thin "+" bar while a clip is dragged, which grows into a
    // full lane (smoothly) when the clip is held over it; a full lane while a take goes to a
    // new lane. The other lanes keep their height until the bar grows.
    double extraRowH() const;
    double rowHeight(int lane) const;  // a lane's height; the extra row's for lane == laneCount
    void updateExtraRow();             // aims the extra row at what the drag or the record arm needs
    double extraT_ = 0.0;              // 0 none ... 1 thin bar ... 2 full lane (animated)
    double extraTarget_ = 0.0;
    int lastLaneCount_ = 0;
    bool overNewRow_ = false;          // the dragged clip is over the extra row
    QVariantAnimation* extraAnim_ = nullptr;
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
    // Warp markers (app/warp.h): the lines and handles in a clip; while one is dragged, the
    // speed of the audio on each side.
    void paintWarpMarkers(QPainter& p, const AudioClip& c, const QRectF& r, double bodyTop, bool dragged);
    int warpMarkerAt(const AudioClip& c, QPointF pos) const;  // -1: none within reach
    int warpIndex_ = -1;                                       // the marker being dragged
    std::pair<std::string, int> hoverWarp_{std::string(), -1};  // clip id and marker under the mouse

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
    // Dragging a flag in the ruler: its number and new time (flag 1 is bar 1: the downbeat).
    std::optional<std::pair<int, double>> flagDrag_;
    double flagGrabX_ = 0.0;
    int flagAt(QPointF pos) const;  // the flag whose tag is under pos; 0 = none
    // The mute switches: a press sets the state, dragging over other lanes' switches gives
    // them the same; one edit on release.
    int muteSwitchAt(QPointF pos) const;  // the lane whose switch is under pos; -1 = none
    std::optional<bool> muteDrag_;
    std::set<int> muteLanes_;
};

// Shared painting helper: beat/bar grid lines and bar numbers for a time-proportional view.
void paintBeatGrid(QPainter& p, const TimelineModel& tl, const Controller& c, const QRect& area,
                   bool labels);
// The numbered flags (app/flags.h) as tags at the top of `ruler`, with a line down it;
// `dragged` draws that flag at its new time.
void paintFlags(QPainter& p, const TimelineModel& tl, const Controller& c, const QRect& ruler,
                std::optional<std::pair<int, double>> dragged = std::nullopt);
QString flagLabel(const Flag& f);                      // "2" or "2 Chorus"
QRectF flagTag(const Flag& f, double x, double top);  // the tag of a flag at x

}  // namespace fl::ui
