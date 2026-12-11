#include "export/video_export.h"

#include <QFont>
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "app/editing.h"
#include "core/pitch.h"
#include "export/mp4_writer.h"
#include "export/tab_layout.h"

namespace fl {

namespace {

// The video's look: the tab on white paper as printed, a dark bar with the title on top and
// the playhead and lit notes in FretLogic's amber.
const QColor kPaper(252, 251, 248);
const QColor kBar(27, 30, 35);
const QColor kBarText(226, 229, 234);
const QColor kBarMuted(139, 148, 161);
const QColor kAccent(232, 163, 61);

QFont font(double px, bool bold = false) {
    QFont f(QStringLiteral("Segoe UI"));
    f.setPixelSize(std::max(1, static_cast<int>(std::lround(px))));
    f.setBold(bold);
    return f;
}

QString clock(double s) {
    const int t = std::max(0, static_cast<int>(s));
    return QString("%1:%2").arg(t / 60).arg(t % 60, 2, 10, QChar('0'));
}

}  // namespace

TabVideoRenderer::TabVideoRenderer(const Project& project, const VideoOptions& options)
    : project_(project), o_(options) {
    LayoutOptions lo;
    lo.header = false;
    lo.rhythm = true;
    layout_ = std::make_unique<TabLayout>(project_, soundingNotes(project_), lo);
    pxPerMm_ = o_.width / TabLayout::kPageW;  // the page's width fills the frame
}

TabVideoRenderer::~TabVideoRenderer() = default;

QImage TabVideoRenderer::frame(double songS) {
    const int W = o_.width, H = o_.height;
    const double u = H / 1080.0;  // sizes are designed for 1080p
    const double barH = std::round(84 * u), footH = std::round(30 * u);
    QImage img(W, H, QImage::Format_RGB32);
    img.fill(kPaper);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);

    const double ticks = project_.tempoMap.secondsToTicks(songS);
    const auto pos = layout_->position(ticks);
    // The window over the pages (stacked top to bottom): the line being played sits a little
    // below the top, so the lines after it can be read ahead. The scroll glides between lines.
    const double viewMm = (H - barH - footH) / pxPerMm_;
    if (pos) {
        const double target = std::max(0.0, pos->page * TabLayout::kPageH + pos->top - 14.0);
        const double dt = lastS_ < 0 ? 1e9 : std::max(0.0, songS - lastS_);
        if (scrollMm_ < 0 || dt > 2.0) scrollMm_ = target;
        else scrollMm_ += (target - scrollMm_) * (1.0 - std::exp(-dt / 0.16));
    }
    if (scrollMm_ < 0) scrollMm_ = 0;
    lastS_ = songS;

    // The notes sounding now are lit.
    lit_ = 0;
    EngraveStyle st;
    st.paper = kPaper;
    st.noteHighlight = [&](const TabNote& n) {
        const bool on = ticks >= static_cast<double>(n.startTick) && ticks < static_cast<double>(n.endTick());
        if (on) ++lit_;
        return on ? QColor(kAccent.red(), kAccent.green(), kAccent.blue(), 150) : QColor(0, 0, 0, 0);
    };
    st.noteInk = [&](const TabNote& n) {
        const bool on = ticks >= static_cast<double>(n.startTick) && ticks < static_cast<double>(n.endTick());
        return on ? QColor(0, 0, 0) : QColor(20, 20, 20);
    };
    p.save();
    p.setClipRect(QRectF(0, barH, W, H - barH - footH));
    const int first = std::max(0, static_cast<int>(std::floor(scrollMm_ / TabLayout::kPageH)));
    const int last = std::min(layout_->pageCount() - 1, static_cast<int>(std::floor((scrollMm_ + viewMm) / TabLayout::kPageH)));
    for (int page = first; page <= last; ++page) {
        p.save();
        p.translate(0, barH + (page * TabLayout::kPageH - scrollMm_) * pxPerMm_);
        layout_->paintPage(p, page, pxPerMm_, st);
        p.restore();
    }
    // The playhead through the line being played.
    playheadX_ = -1;
    if (pos) {
        const double y0 = barH + (pos->page * TabLayout::kPageH + pos->top - scrollMm_) * pxPerMm_;
        const double y1 = barH + (pos->page * TabLayout::kPageH + pos->bottom - scrollMm_) * pxPerMm_;
        playheadX_ = pos->x * pxPerMm_;
        p.setPen(QPen(kAccent, std::max(2.0, 3.0 * u), Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(playheadX_, y0 - 7 * u), QPointF(playheadX_, y1 + 7 * u));
        p.setPen(Qt::NoPen);
        p.setBrush(kAccent);
        const double t = 7 * u;
        p.drawPolygon(QPolygonF({{playheadX_ - t, y0 - 7 * u - t * 1.2}, {playheadX_ + t, y0 - 7 * u - t * 1.2}, {playheadX_, y0 - 7 * u}}));
    }
    p.restore();

    // Title bar: the song, what it is played on, and where we are.
    p.fillRect(QRectF(0, 0, W, barH), kBar);
    const double pad = 36 * u;
    p.setPen(kBarText);
    p.setFont(font(30 * u, true));
    const QString title = QString::fromStdString(project_.title.empty() ? std::string("Untitled") : project_.title);
    p.drawText(QRectF(pad, 10 * u, W * 0.62, 40 * u), Qt::AlignLeft | Qt::AlignVCenter, title);
    QString sub = QString::fromStdString(project_.instrument.tuning.name);
    if (project_.instrument.capo > 0) sub += QString(" · capo %1").arg(project_.instrument.capo);
    sub += QString(" · %1 BPM").arg(std::lround(project_.tempoMap.averageBpm()));
    if (!o_.subtitle.empty()) sub += " · " + QString::fromStdString(o_.subtitle);
    p.setPen(kBarMuted);
    p.setFont(font(17 * u));
    p.drawText(QRectF(pad, 48 * u, W * 0.62, 26 * u), Qt::AlignLeft | Qt::AlignVCenter, sub);
    const TimeSignature ts = project_.tempoMap.timeSignature();
    const int bar = static_cast<int>(std::floor(std::max(0.0, ticks) / ts.ticksPerBar())) + 1;
    const int bars = std::max(1, layout_->songBarCount());
    p.setPen(kBarText);
    p.setFont(font(26 * u, true));
    p.drawText(QRectF(W * 0.6, 10 * u, W * 0.4 - pad, 40 * u), Qt::AlignRight | Qt::AlignVCenter,
               QString("Bar %1 / %2").arg(std::clamp(bar, 1, bars)).arg(bars));
    p.setPen(kBarMuted);
    p.setFont(font(17 * u));
    const double end = o_.toS > o_.fromS ? o_.toS : songS;
    p.drawText(QRectF(W * 0.6, 48 * u, W * 0.4 - pad, 26 * u), Qt::AlignRight | Qt::AlignVCenter,
               QString("%1 / %2").arg(clock(songS - o_.fromS), clock(end - o_.fromS)));

    // Footer: a progress line, and where the video was made.
    const QRectF foot(0, H - footH, W, footH);
    p.fillRect(foot, kBar);
    const double frac = end > o_.fromS ? std::clamp((songS - o_.fromS) / (end - o_.fromS), 0.0, 1.0) : 0.0;
    p.fillRect(QRectF(0, H - footH, W * frac, 4 * u), kAccent);
    p.setPen(kBarMuted);
    p.setFont(font(14 * u));
    p.drawText(foot.adjusted(pad, 4 * u, -pad, 0), Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("FretLogic"));
    return img;
}

void exportVideo(const Project& project, const VideoAudio& audio, const std::filesystem::path& file,
                 const VideoOptions& options, const std::function<bool(double)>& progress) {
    VideoOptions o = options;
    o.width &= ~1;
    o.height &= ~1;
    o.fps = std::clamp(o.fps, 10, 60);
    const int rate = audio.rate == 44100 ? 44100 : 48000;
    if (audio.rate != rate && !audio.stereo.empty())
        throw std::runtime_error("The sound must be at 44.1 or 48 kHz for the video");
    double end = o.toS;
    if (end <= o.fromS) {
        end = static_cast<double>(audio.stereo.size() / 2) / rate;
        for (const TabNote& n : project.notes) end = std::max(end, project.tempoMap.ticksToSeconds(static_cast<double>(n.endTick())) + 1.0);
    }
    o.toS = end;
    if (end - o.fromS < 0.2) throw std::runtime_error("There is nothing to make a video of");

    Mp4Format f;
    f.width = o.width;
    f.height = o.height;
    f.fps = o.fps;
    f.sampleRate = rate;
    f.videoKbps = o.height >= 1000 ? 8000 : 5000;
    Mp4Writer writer;
    writer.open(file, f);
    TabVideoRenderer renderer(project, o);
    const int64_t frames = static_cast<int64_t>(std::ceil((end - o.fromS) * o.fps));
    const size_t first = static_cast<size_t>(std::max(0.0, o.fromS) * rate);
    std::vector<int16_t> pcm;
    size_t written = 0;  // audio frames written
    try {
        for (int64_t i = 0; i < frames; ++i) {
            const double t = o.fromS + static_cast<double>(i) / o.fps;
            writer.writeFrame(renderer.frame(t));
            // The sound up to the end of this frame.
            const size_t upTo = static_cast<size_t>(std::llround(static_cast<double>(i + 1) / o.fps * rate));
            if (upTo > written) {
                const size_t n = upTo - written;
                pcm.assign(2 * n, 0);
                for (size_t k = 0; k < n; ++k)
                    for (int ch = 0; ch < 2; ++ch) {
                        const size_t idx = 2 * (first + written + k) + static_cast<size_t>(ch);
                        const float v = idx < audio.stereo.size() ? audio.stereo[idx] : 0.f;
                        pcm[2 * k + static_cast<size_t>(ch)] = static_cast<int16_t>(std::lround(std::clamp(v, -1.f, 1.f) * 32767.f));
                    }
                writer.writeAudio(pcm.data(), n);
                written = upTo;
            }
            if (progress && i % 5 == 0 && !progress(static_cast<double>(i) / static_cast<double>(frames))) {
                writer.finish();
                std::error_code ec;
                std::filesystem::remove(file, ec);
                throw std::runtime_error("Cancelled");
            }
        }
        writer.finish();
    } catch (...) {
        std::error_code ec;
        std::filesystem::remove(file, ec);
        throw;
    }
    if (progress) progress(1.0);
}

}  // namespace fl
