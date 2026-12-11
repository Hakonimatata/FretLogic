#pragma once
// A video of the tab playing along with its sound (File › Export Video): the tab engraved as
// in the PDF (export/tab_layout.h), scrolling so the line being played stays near the top,
// with a playhead and the sounding notes lit, a title bar and a progress line. The sound is
// given by the caller (the recording, the tab as FretLogic plays it, or both). Written as MP4
// (H.264 + AAC) by export/mp4_writer.h.

#include <QImage>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "core/project.h"

namespace fl {

class TabLayout;

struct VideoOptions {
    int width = 1920, height = 1080;
    int fps = 30;
    double fromS = 0.0;  // the stretch of the song in the video
    double toS = -1.0;   // -1 = the end (the sound's length, or the last note)
    std::string subtitle;  // under the title (e.g. "Tab · original recording")
};

// The sound for the video: interleaved stereo at `rate`, sample 0 = song time 0.
struct VideoAudio {
    std::vector<float> stereo;
    int rate = 48000;
};

// Draws the frames one after another (the scrolling is smoothed from frame to frame).
class TabVideoRenderer {
public:
    TabVideoRenderer(const Project& project, const VideoOptions& options);
    ~TabVideoRenderer();
    QImage frame(double songS);  // the next frame, at song time songS
    // Where the playhead was drawn in the last frame (px), and the notes lit (smoke tests).
    double playheadX() const { return playheadX_; }
    int litNotes() const { return lit_; }

private:
    Project project_;
    VideoOptions o_;
    std::unique_ptr<TabLayout> layout_;
    double pxPerMm_ = 1.0;
    double scrollMm_ = -1.0;  // top of the window over the stacked pages (mm), smoothed
    double lastS_ = -1.0;
    double playheadX_ = 0.0;
    int lit_ = 0;
};

// Renders and encodes the video. progress(0 ... 1) is called now and then; returning false
// cancels (the unfinished file is deleted). Throws std::runtime_error on failure.
void exportVideo(const Project& project, const VideoAudio& audio, const std::filesystem::path& file,
                 const VideoOptions& options, const std::function<bool(double)>& progress = {});

}  // namespace fl
