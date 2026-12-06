#include "app/clips.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "core/notes.h"

namespace fl {

double sourceDurationS(const Project& p, const std::string& take) {
    if (take.empty()) return p.audio ? p.audio->durationS : 0.0;
    for (const AudioTake& t : p.takes)
        if (t.id == take) return t.ref.durationS;
    return 0.0;
}

bool clipsAreImplicit(const Project& p) { return !p.clipsEdited && p.clips.empty() && p.takes.empty(); }

std::vector<AudioClip> effectiveClips(const Project& p) {
    if (p.clipsEdited || !p.clips.empty()) return p.clips;
    std::vector<AudioClip> out;
    if (p.audio && p.audio->durationS > 0) {
        AudioClip c;
        c.id = "main";
        c.lengthS = p.audio->durationS;
        out.push_back(c);
    }
    return out;
}

void materializeClips(Project& p) {
    if (p.clipsEdited) return;
    p.clips = effectiveClips(p);
    p.clipsEdited = true;
}

int laneCount(const Project& p) {
    int n = 1;
    for (const AudioClip& c : effectiveClips(p)) n = std::max(n, c.lane + 1);
    return n;
}

const AudioClip* findClip(const Project& p, const std::string& id) {
    for (const AudioClip& c : p.clips)
        if (c.id == id) return &c;
    return nullptr;
}

namespace {

AudioClip* findMutable(Project& p, const std::string& id) {
    for (AudioClip& c : p.clips)
        if (c.id == id) return &c;
    return nullptr;
}

}  // namespace

std::optional<AudioClip> clipAt(const Project& p, double t, int lane) {
    std::optional<AudioClip> best;
    for (const AudioClip& c : effectiveClips(p))  // later clips are drawn on top
        if (c.lane == lane && t >= c.startS && t < c.endS()) best = c;
    return best;
}

std::optional<std::string> splitClip(Project& p, const std::string& id, double atS) {
    materializeClips(p);
    AudioClip* c = findMutable(p, id);
    if (!c || atS <= c->startS + kMinClipS || atS >= c->endS() - kMinClipS) return std::nullopt;
    AudioClip right = *c;
    right.id = newId();
    const double leftLen = atS - c->startS;
    right.startS = atS;
    right.sourceStartS = c->sourceStartS + leftLen;
    right.lengthS = c->lengthS - leftLen;
    c->lengthS = leftLen;
    p.clips.push_back(right);
    return right.id;
}

int splitAt(Project& p, double atS, std::optional<int> lane) {
    materializeClips(p);
    std::vector<std::string> ids;
    for (const AudioClip& c : p.clips)
        if ((!lane || c.lane == *lane) && atS > c.startS && atS < c.endS()) ids.push_back(c.id);
    int n = 0;
    for (const std::string& id : ids) n += splitClip(p, id, atS) ? 1 : 0;
    return n;
}

bool removeClip(Project& p, const std::string& id) {
    materializeClips(p);
    const auto before = p.clips.size();
    std::erase_if(p.clips, [&](const AudioClip& c) { return c.id == id; });
    return p.clips.size() != before;
}

double freeClipStart(const Project& p, const std::string& id, int lane, double desiredS, double lengthS) {
    std::vector<std::pair<double, double>> busy;  // the other clips on the lane, merged
    for (const AudioClip& o : effectiveClips(p))
        if (o.lane == lane && o.id != id && o.lengthS > 0) busy.emplace_back(o.startS, o.endS());
    std::sort(busy.begin(), busy.end());
    std::vector<std::pair<double, double>> merged;
    for (const auto& b : busy) {
        if (!merged.empty() && b.first <= merged.back().second)
            merged.back().second = std::max(merged.back().second, b.second);
        else
            merged.push_back(b);
    }
    constexpr double kEps = 1e-9;
    const double inf = std::numeric_limits<double>::infinity();
    const double want = std::max(0.0, desiredS);
    double best = want, bestDist = inf;
    double gapStart = 0.0;
    for (size_t i = 0; i <= merged.size(); ++i) {
        const double gapEnd = i < merged.size() ? merged[i].first : inf;
        if (gapEnd - gapStart >= lengthS - kEps) {  // the clip fits in this gap
            const double s = std::clamp(want, gapStart, std::max(gapStart, gapEnd - lengthS));
            if (std::abs(s - want) < bestDist) {
                bestDist = std::abs(s - want);
                best = s;
            }
        }
        if (i < merged.size()) gapStart = std::max(gapStart, merged[i].second);
    }
    return best;
}

std::pair<double, double> clipRoom(const Project& p, const std::string& id) {
    const std::vector<AudioClip> all = effectiveClips(p);
    const auto self = std::find_if(all.begin(), all.end(), [&](const AudioClip& c) { return c.id == id; });
    double lo = 0.0, hi = std::numeric_limits<double>::infinity();
    if (self == all.end()) return {lo, hi};
    for (const AudioClip& o : all) {
        if (o.lane != self->lane || o.id == id) continue;
        if (o.startS < self->startS) lo = std::max(lo, std::min(o.endS(), self->startS));
        else hi = std::min(hi, std::max(o.startS, self->endS()));
    }
    return {lo, hi};
}

bool moveClip(Project& p, const std::string& id, double startS, int lane) {
    materializeClips(p);
    AudioClip* c = findMutable(p, id);
    if (!c) return false;
    c->lane = std::clamp(lane, 0, 63);
    c->startS = freeClipStart(p, id, c->lane, startS, c->lengthS);
    return true;
}

bool trimClip(Project& p, const std::string& id, double startS, double endS) {
    materializeClips(p);
    AudioClip* c = findMutable(p, id);
    if (!c) return false;
    const double srcLen = sourceDurationS(p, c->take);
    // Timeline time t plays source time t - (startS - sourceStartS).
    const double offset = c->startS - c->sourceStartS;
    const auto [roomLo, roomHi] = clipRoom(p, id);
    double s = std::max({startS, offset, roomLo});
    double e = std::min(endS, roomHi);
    if (srcLen > 0) e = std::min(e, offset + srcLen);
    if (e - s < kMinClipS) return false;
    c->startS = s;
    c->sourceStartS = s - offset;
    c->lengthS = e - s;
    return true;
}

bool setClipMuted(Project& p, const std::string& id, bool muted) {
    materializeClips(p);
    AudioClip* c = findMutable(p, id);
    if (!c || c->muted == muted) return false;
    c->muted = muted;
    return true;
}

bool setClipGain(Project& p, const std::string& id, double gain) {
    materializeClips(p);
    AudioClip* c = findMutable(p, id);
    if (!c) return false;
    c->gain = std::clamp(gain, 0.0, 16.0);  // up to +24 dB: a quiet microphone take
    return true;
}

int cutRange(Project& p, double fromS, double toS, std::optional<int> lane) {
    if (toS - fromS < 1e-6) return 0;
    materializeClips(p);
    int changed = 0;
    std::vector<AudioClip> out;
    for (const AudioClip& c : p.clips) {
        if ((lane && c.lane != *lane) || c.endS() <= fromS || c.startS >= toS) {
            out.push_back(c);
            continue;
        }
        ++changed;
        if (c.startS < fromS - kMinClipS) {  // the part before the range
            AudioClip left = c;
            left.lengthS = fromS - c.startS;
            out.push_back(left);
        }
        if (c.endS() > toS + kMinClipS) {  // the part after it
            AudioClip right = c;
            right.id = c.startS < fromS - kMinClipS ? newId() : c.id;
            right.startS = toS;
            right.sourceStartS = c.sourceStartS + (toS - c.startS);
            right.lengthS = c.endS() - toS;
            out.push_back(right);
        }
    }
    p.clips = std::move(out);
    return changed;
}

int nextFreeLane(const Project& p) {
    int n = 0;
    for (const AudioClip& c : effectiveClips(p)) n = std::max(n, c.lane + 1);
    return n;
}

std::string addTakeClip(Project& p, const AudioTake& take, double startS, TakeMode mode, int lane) {
    materializeClips(p);
    p.takes.push_back(take);
    AudioClip c;
    c.id = newId();
    c.take = take.id;
    c.startS = startS;
    c.lengthS = take.ref.durationS;
    if (c.startS < 0) {  // began before the song: drop the part before 0 s
        c.sourceStartS = -c.startS;
        c.lengthS = std::max(kMinClipS, c.lengthS + c.startS);
        c.startS = 0.0;
    }
    if (mode == TakeMode::Overwrite) {
        lane = std::clamp(lane, 0, 63);
        cutRange(p, c.startS, c.endS(), lane);
        c.lane = lane;
    } else {
        c.lane = std::max(1, nextFreeLane(p));
    }
    p.clips.push_back(c);
    return c.id;
}

// ------------------------------------------------------------------ lanes

LaneSettings laneSettings(const Project& p, int lane) {
    return lane >= 0 && static_cast<size_t>(lane) < p.lanes.size() ? p.lanes[static_cast<size_t>(lane)] : LaneSettings{};
}

void setLaneSettings(Project& p, int lane, const LaneSettings& s) {
    if (lane < 0 || lane > 63) return;
    if (p.lanes.size() <= static_cast<size_t>(lane)) p.lanes.resize(static_cast<size_t>(lane) + 1);
    p.lanes[static_cast<size_t>(lane)] = s;
    while (!p.lanes.empty() && p.lanes.back() == LaneSettings{}) p.lanes.pop_back();  // keep files tidy
}

std::string laneName(const Project& p, int lane) {
    const LaneSettings s = laneSettings(p, lane);
    if (!s.name.empty()) return s.name;
    return lane == 0 ? "Recording" : "Lane " + std::to_string(lane + 1);
}

std::vector<AudioClip> audibleClips(const Project& p) {
    std::vector<AudioClip> out = effectiveClips(p);
    for (AudioClip& c : out) {
        const LaneSettings s = laneSettings(p, c.lane);
        c.gain *= s.gain;
        c.muted = c.muted || s.muted;
    }
    return out;
}

std::vector<AudioClip> scopeClips(const Project& p, const AnalysisScope& scope) {
    std::vector<AudioClip> out;
    for (AudioClip c : effectiveClips(p)) {
        if (c.muted) continue;
        const LaneSettings s = laneSettings(p, c.lane);
        switch (scope.kind) {
        case AnalysisScope::Kind::Mix:
            if (s.muted || s.reference) continue;
            c.gain *= s.gain;
            break;
        case AnalysisScope::Kind::Lane:
            if (c.lane != scope.lane) continue;
            break;
        case AnalysisScope::Kind::Clip:
            if (c.id != scope.clip) continue;
            break;
        }
        out.push_back(c);
    }
    return out;
}

std::optional<std::pair<double, double>> scopeSpan(const Project& p, const AnalysisScope& scope) {
    const std::vector<AudioClip> clips = scopeClips(p, scope);
    if (clips.empty()) return std::nullopt;
    double a = clips.front().startS, b = clips.front().endS();
    for (const AudioClip& c : clips) {
        a = std::min(a, c.startS);
        b = std::max(b, c.endS());
    }
    return std::make_pair(a, b);
}

int scopeLane(const Project& p, const AnalysisScope& scope) {
    const std::vector<AudioClip> clips = scopeClips(p, scope);
    if (clips.empty()) return scope.kind == AnalysisScope::Kind::Lane ? scope.lane : -1;
    const int lane = clips.front().lane;
    for (const AudioClip& c : clips)
        if (c.lane != lane) return -1;
    return lane;
}

}  // namespace fl
