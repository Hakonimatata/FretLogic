#include "tab/repetition.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace fl {

namespace {

struct Slot {
    int pitch;
    long pos;  // 16ths from the bar start
};

bool contains(const std::vector<Slot>& bar, int pitch, long pos) {
    return std::any_of(bar.begin(), bar.end(), [&](const Slot& s) { return s.pitch == pitch && std::abs(s.pos - pos) <= 1; });
}

double similarity(const std::vector<Slot>& a, const std::vector<Slot>& b) {
    int common = 0;
    for (const Slot& s : a) common += contains(b, s.pitch, s.pos) ? 1 : 0;
    const int uni = static_cast<int>(a.size() + b.size()) - common;
    return uni > 0 ? static_cast<double>(common) / uni : 0.0;
}

}  // namespace

std::vector<RepetitionSupport> repetitionSupport(const std::vector<TabNote>& notes, const TempoMap& map,
                                                 const RepetitionSettings& s) {
    std::vector<RepetitionSupport> out(notes.size());
    const Tick barLen = map.timeSignature().ticksPerBar();
    const Tick sixteenth = kPPQ / 4;
    if (barLen <= 0 || notes.empty()) return out;
    std::map<long, std::vector<Slot>> bars;
    std::vector<std::pair<long, long>> where(notes.size());  // bar, position
    for (size_t i = 0; i < notes.size(); ++i) {
        const Tick t = notes[i].startTick;
        const long bar = static_cast<long>(std::floor(static_cast<double>(t) / barLen));
        const long pos = std::lround(static_cast<double>(t - bar * barLen) / sixteenth);
        where[i] = {bar, pos};
        bars[bar].push_back({notes[i].pitch, pos});
    }
    // Repetitions of every bar.
    std::map<long, std::vector<long>> similar;
    for (auto a = bars.begin(); a != bars.end(); ++a) {
        if (static_cast<int>(a->second.size()) < s.minNotes) continue;
        for (auto b = std::next(a); b != bars.end(); ++b) {
            if (static_cast<int>(b->second.size()) < s.minNotes) continue;
            if (similarity(a->second, b->second) >= s.minSimilarity) {
                similar[a->first].push_back(b->first);
                similar[b->first].push_back(a->first);
            }
        }
    }
    for (size_t i = 0; i < notes.size(); ++i) {
        const auto it = similar.find(where[i].first);
        if (it == similar.end()) continue;
        int with = 0;
        for (long other : it->second) with += contains(bars[other], notes[i].pitch, where[i].second) ? 1 : 0;
        out[i].repeats = static_cast<int>(it->second.size());
        out[i].support = static_cast<double>(with) / static_cast<double>(it->second.size());
    }
    return out;
}

void applyRepetitionConfidence(std::vector<TabNote>& notes, const TempoMap& map, const RepetitionSettings& s,
                               const std::unordered_set<std::string>* only) {
    if (s.weight <= 0) return;
    const std::vector<RepetitionSupport> sup = repetitionSupport(notes, map, s);
    for (size_t i = 0; i < notes.size(); ++i) {
        if (sup[i].repeats == 0 || sup[i].support >= 0.5 || notes[i].source != NoteSource::Detected) continue;
        if (only && !only->contains(notes[i].id)) continue;
        const double against = (1.0 - 2.0 * sup[i].support) * std::min(1.0, sup[i].repeats / 2.0);
        notes[i].confidence = std::max(0.02, notes[i].confidence - s.weight * against);
    }
}

}  // namespace fl
