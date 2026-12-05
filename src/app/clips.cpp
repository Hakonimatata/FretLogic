#include "app/clips.h"

#include <algorithm>
#include <cmath>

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

bool moveClip(Project& p, const std::string& id, double startS, int lane) {
    materializeClips(p);
    AudioClip* c = findMutable(p, id);
    if (!c) return false;
    c->startS = std::max(0.0, startS);
    c->lane = std::clamp(lane, 0, 63);
    return true;
}

bool trimClip(Project& p, const std::string& id, double startS, double endS) {
    materializeClips(p);
    AudioClip* c = findMutable(p, id);
    if (!c) return false;
    const double srcLen = sourceDurationS(p, c->take);
    // Timeline time t plays source time t - (startS - sourceStartS).
    const double offset = c->startS - c->sourceStartS;
    double s = std::max({startS, offset, 0.0});
    double e = endS;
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

std::string addTakeClip(Project& p, const AudioTake& take, double startS, TakeMode mode) {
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
        cutRange(p, c.startS, c.endS(), 0);
        c.lane = 0;
    } else {
        c.lane = std::max(1, nextFreeLane(p));
    }
    p.clips.push_back(c);
    return c.id;
}

}  // namespace fl
