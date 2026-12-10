#include "tab/repeats.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace fl {

std::string barPrintKey(const Measure& m, const std::vector<TabNote>& notes) {
    std::string key;
    for (const RhythmEvent& e : m.events) {
        key += std::to_string(e.start - m.start) + ':' + std::to_string(e.duration) + ':' + std::to_string(e.value.base) +
               (e.value.dotted ? "d" : "") + (e.value.triplet ? "t" : "") + (e.rest ? "r" : "") + '[';
        std::vector<std::string> chord;
        for (size_t ni : e.notes) {
            if (ni >= notes.size()) continue;
            const TabNote& n = notes[ni];
            chord.push_back(std::to_string(n.position.string) + '/' + std::to_string(n.position.fret) + '/' +
                            std::to_string(static_cast<int>(n.technique)) + '/' + std::to_string(n.bendSemitones) +
                            (n.letRing ? "L" : ""));
        }
        std::sort(chord.begin(), chord.end());
        for (const std::string& c : chord) key += c + ',';
        key += ']';
    }
    return key;
}

namespace {
std::vector<std::string> noteKeys(const Measure& m, const std::vector<TabNote>& notes) {
    std::vector<std::string> keys;
    const Tick sixteenth = kPPQ / 4;
    for (const RhythmEvent& e : m.events)
        for (size_t ni : e.notes) {
            if (ni >= notes.size()) continue;
            const TabNote& n = notes[ni];
            const long pos = static_cast<long>(std::lround(static_cast<double>(e.start - m.start) / sixteenth));
            keys.push_back(std::to_string(pos) + '/' + std::to_string(n.position.string) + '/' +
                           std::to_string(n.position.fret));
        }
    std::sort(keys.begin(), keys.end());
    return keys;
}
}  // namespace

int barNoteDifference(const Measure& a, const Measure& b, const std::vector<TabNote>& notes) {
    const std::vector<std::string> ka = noteKeys(a, notes), kb = noteKeys(b, notes);
    std::vector<std::string> onlyA, onlyB;
    std::set_difference(ka.begin(), ka.end(), kb.begin(), kb.end(), std::back_inserter(onlyA));
    std::set_difference(kb.begin(), kb.end(), ka.begin(), ka.end(), std::back_inserter(onlyB));
    return static_cast<int>(std::max(onlyA.size(), onlyB.size()));
}

std::vector<PrintedBar> printedBars(const std::vector<Measure>& measures, const std::vector<TabNote>& notes, int first,
                                    int last, bool condense, int tolerance, int maxBlockBars) {
    std::vector<PrintedBar> out;
    last = std::min(last, static_cast<int>(measures.size()) - 1);
    first = std::max(first, 0);
    if (last < first) return out;
    if (!condense) {
        for (int m = first; m <= last; ++m) out.push_back({m, false, false, 0, 0, false, {m}});
        return out;
    }
    std::vector<std::string> key(measures.size());
    std::vector<bool> empty(measures.size(), true);
    std::vector<int> noteCount(measures.size(), 0);
    for (int m = first; m <= last; ++m) {
        key[static_cast<size_t>(m)] = barPrintKey(measures[static_cast<size_t>(m)], notes);
        for (const RhythmEvent& e : measures[static_cast<size_t>(m)].events) {
            if (!e.rest && !e.notes.empty()) empty[static_cast<size_t>(m)] = false;
            noteCount[static_cast<size_t>(m)] += static_cast<int>(e.notes.size());
        }
    }
    auto exact = [&](int a, int b) { return key[static_cast<size_t>(a)] == key[static_cast<size_t>(b)]; };
    auto same = [&](int a, int b) {
        if (exact(a, b)) return true;
        if (tolerance <= 0 || noteCount[static_cast<size_t>(a)] < 3 || noteCount[static_cast<size_t>(b)] < 3) return false;
        return barNoteDifference(measures[static_cast<size_t>(a)], measures[static_cast<size_t>(b)], notes) <= tolerance;
    };
    // Bars [a, a+len) and [b, b+len) print alike.
    auto sameRun = [&](int a, int b, int len) {
        for (int k = 0; k < len; ++k)
            if (!same(a + k, b + k)) return false;
        return true;
    };
    auto allEmpty = [&](int a, int len) {
        for (int k = 0; k < len; ++k)
            if (!empty[static_cast<size_t>(a + k)]) return false;
        return true;
    };
    for (int i = first; i <= last;) {
        int bestSaving = 0, bestLen = 0, bestTimes = 0;
        bool bestVolta = false;
        for (int len = 1; len <= maxBlockBars && i + 2 * len - 1 <= last; ++len) {
            if (allEmpty(i, len)) continue;
            int times = 1;
            while (i + (times + 1) * len - 1 <= last && sameRun(i, i + times * len, len)) ++times;
            if (times >= 2 && len * (times - 1) > bestSaving) {
                bestSaving = len * (times - 1);
                bestLen = len;
                bestTimes = times;
                bestVolta = false;
            }
            // First and second endings: the passage comes back with a different last bar.
            if (len >= 2 && sameRun(i, i + len, len - 1) && !same(i + len - 1, i + 2 * len - 1) && len - 1 > bestSaving) {
                bestSaving = len - 1;
                bestLen = len;
                bestTimes = 2;
                bestVolta = true;
            }
        }
        if (bestSaving == 0) {
            out.push_back({i, false, false, 0, 0, false, {i}});
            ++i;
            continue;
        }
        bool varies = false;  // a folded pass is only nearly alike (tolerance)
        const int passes = bestVolta ? 2 : bestTimes, common = bestVolta ? bestLen - 1 : bestLen;
        for (int t = 1; t < passes; ++t)
            for (int k = 0; k < common; ++k) varies |= !exact(i + k, i + t * bestLen + k);
        for (int k = 0; k < bestLen; ++k) {
            PrintedBar b{i + k};
            b.varies = varies;
            b.repeatStart = k == 0;
            // The passes it stands for: every pass, except that a first ending is played once.
            const int plays = bestVolta && k == bestLen - 1 ? 1 : passes;
            for (int t = 0; t < plays; ++t) b.plays.push_back(i + k + t * bestLen);
            if (k == bestLen - 1) {
                b.repeatEnd = true;
                b.times = bestTimes;
                if (bestVolta) b.ending = 1;
            }
            out.push_back(b);
        }
        if (bestVolta) {
            PrintedBar second{i + 2 * bestLen - 1};
            second.ending = 2;
            second.plays = {i + 2 * bestLen - 1};
            out.push_back(second);
            i += 2 * bestLen;
        } else {
            i += bestLen * bestTimes;
        }
    }
    return out;
}

}  // namespace fl
