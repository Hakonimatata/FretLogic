#include "app/alike.h"

#include <algorithm>
#include <map>
#include <tuple>

#include "tab/quantize.h"

namespace fl {

namespace {

void syncTimes(const Project& p, TabNote& n) {
    n.onsetS = p.tempoMap.ticksToSeconds(static_cast<double>(n.startTick));
    n.durationS = std::max(0.01, p.tempoMap.ticksToSeconds(static_cast<double>(n.endTick())) - n.onsetS);
}

bool patternOrder(const TabNote* a, const TabNote* b) {
    return a->startTick != b->startTick ? a->startTick < b->startTick : a->position.string < b->position.string;
}

}  // namespace

std::vector<Occurrence> findAlike(const Project& p, const IdSet& selection) {
    std::vector<const TabNote*> pattern;
    std::map<int, std::vector<const TabNote*>> byString;  // visible notes, in time order
    Tick end = 0;
    for (const TabNote& n : p.notes) {
        if (!isVisible(p, n)) continue;
        if (selection.count(n.id)) pattern.push_back(&n);
        byString[n.position.string].push_back(&n);
        end = std::max(end, n.endTick());
    }
    if (pattern.empty()) return {};
    std::sort(pattern.begin(), pattern.end(), patternOrder);
    for (auto& [s, v] : byString) std::sort(v.begin(), v.end(), patternOrder);
    const Tick bar = std::max<Tick>(1, p.tempoMap.timeSignature().ticksPerBar());
    const Tick anchor = pattern.front()->startTick;
    const Tick anchorBar = anchor / bar, offset = anchor - anchorBar * bar;
    const Tick tolerance = kPPQ / 16;  // a 64th: transcribed notes are not always on the grid

    std::vector<Occurrence> out;
    Occurrence self;
    for (const TabNote* n : pattern) self.push_back(n->id);
    out.push_back(self);
    for (Tick b = 0; b * bar <= end; ++b) {
        if (b == anchorBar) continue;
        const Tick at = b * bar + offset;
        Occurrence occ;
        for (const TabNote* q : pattern) {
            const Tick want = at + (q->startTick - anchor);
            const auto& line = byString[q->position.string];
            auto it = std::lower_bound(line.begin(), line.end(), want - tolerance,
                                       [](const TabNote* n, Tick t) { return n->startTick < t; });
            const TabNote* hit = nullptr;
            for (; it != line.end() && (*it)->startTick <= want + tolerance; ++it)
                if ((*it)->position.fret == q->position.fret && (*it)->technique == q->technique &&
                    std::find(occ.begin(), occ.end(), (*it)->id) == occ.end()) {
                    hit = *it;
                    break;
                }
            if (!hit) {
                occ.clear();
                break;
            }
            occ.push_back(hit->id);
        }
        if (!occ.empty()) out.push_back(std::move(occ));
    }
    return out;
}

IdSet alikeIds(const std::vector<Occurrence>& occurrences) {
    IdSet out;
    for (const Occurrence& o : occurrences) out.insert(o.begin(), o.end());
    return out;
}

std::vector<std::string> sameRole(const std::vector<Occurrence>& occurrences, const std::string& id) {
    for (const Occurrence& o : occurrences) {
        const auto it = std::find(o.begin(), o.end(), id);
        if (it == o.end()) continue;
        const auto k = static_cast<size_t>(it - o.begin());
        std::vector<std::string> out;
        for (const Occurrence& other : occurrences)
            if (k < other.size() && std::find(out.begin(), out.end(), other[k]) == out.end()) out.push_back(other[k]);
        return out;
    }
    return {id};
}

std::vector<std::string> makeBarLike(Project& p, int source, int target) {
    if (source < 0 || target < 0 || source == target) throw EditError("Choose two different bars");
    const Tick bar = p.tempoMap.timeSignature().ticksPerBar();
    const Tick s0 = source * bar, t0 = target * bar;
    auto inBar = [&](const TabNote& n, Tick b0) { return isVisible(p, n) && n.startTick >= b0 && n.startTick < b0 + bar; };
    // What the bar shows, relative to its start.
    auto content = [&](Tick b0) {
        std::vector<std::tuple<Tick, int, int, int, int, bool, Tick, bool>> c;
        for (const TabNote& n : p.notes)
            if (inBar(n, b0))
                c.emplace_back(n.startTick - b0, n.position.string, n.position.fret, static_cast<int>(n.technique),
                               n.bendSemitones, n.letRing, n.durationTicks, n.muted);
        std::sort(c.begin(), c.end());
        return c;
    };
    if (content(s0) == content(t0))
        throw EditError("Bar " + std::to_string(target + 1) + " is like bar " + std::to_string(source + 1) + " already");

    std::vector<TabNote> copies;
    IdSet replaced;
    for (const TabNote& n : p.notes) {
        if (inBar(n, s0)) copies.push_back(n);
        if (inBar(n, t0)) replaced.insert(n.id);
    }
    deleteNotes(p, replaced);
    for (TabNote& c : copies) {
        c.id = newId();
        c.startTick += t0 - s0;
        c.source = NoteSource::Added;
    }
    // One note at a time on a string: a note ringing into a copy stops where it starts, and a
    // copy stops where the next note on its string starts.
    for (TabNote& c : copies) {
        for (TabNote& o : p.notes)
            if (o.position.string == c.position.string && o.startTick < c.startTick && o.endTick() > c.startTick) {
                o.durationTicks = c.startTick - o.startTick;
                syncTimes(p, o);
            }
        Tick next = c.endTick();
        for (const TabNote& o : p.notes)
            if (o.position.string == c.position.string && o.startTick > c.startTick) next = std::min(next, o.startTick);
        for (const TabNote& o : copies)
            if (o.position.string == c.position.string && o.startTick > c.startTick) next = std::min(next, o.startTick);
        c.durationTicks = std::max<Tick>(1, next - c.startTick);
        syncTimes(p, c);
    }
    std::vector<std::string> ids;
    for (const TabNote& c : copies) {
        ids.push_back(c.id);
        p.notes.push_back(c);
    }
    sortNotes(p.notes);
    return ids;
}

}  // namespace fl
