#include "guitar/fretboard.h"

#include <algorithm>
#include <cmath>

namespace fl {

std::vector<FretPosition> candidatePositions(int pitch, const Instrument& inst) {
    std::vector<FretPosition> out;
    for (int s = 1; s <= inst.stringCount(); ++s) {
        const int fret = pitch - inst.effectiveOpenPitch(s);
        if (fret >= 0 && fret <= inst.maxRelativeFret()) out.push_back({s, fret});
    }
    return out;
}

int fretSpan(const std::vector<FretPosition>& positions) {
    int lo = 1000, hi = -1;
    for (const auto& p : positions)
        if (p.fret > 0) {
            lo = std::min(lo, p.fret);
            hi = std::max(hi, p.fret);
        }
    return hi < 0 ? 0 : hi - lo;
}

std::vector<std::vector<FretPosition>> chordCandidates(const std::vector<int>& pitches, const Instrument& inst,
                                                       int maxSpan) {
    std::vector<std::vector<FretPosition>> per;
    for (int p : pitches) {
        per.push_back(candidatePositions(p, inst));
        if (per.back().empty()) return {};
    }
    std::vector<std::vector<FretPosition>> out;
    if (pitches.empty() || static_cast<int>(pitches.size()) > inst.stringCount()) return out;
    std::vector<FretPosition> cur(pitches.size());
    std::vector<bool> used(static_cast<size_t>(inst.stringCount()) + 1, false);
    // Depth-first enumeration with string-uniqueness pruning.
    auto rec = [&](auto&& self, size_t i) -> void {
        if (i == pitches.size()) {
            if (maxSpan < 0 || fretSpan(cur) <= maxSpan) out.push_back(cur);
            return;
        }
        for (const FretPosition& c : per[i]) {
            if (used[static_cast<size_t>(c.string)]) continue;
            used[static_cast<size_t>(c.string)] = true;
            cur[i] = c;
            self(self, i + 1);
            used[static_cast<size_t>(c.string)] = false;
        }
    };
    rec(rec, 0);
    return out;
}

double fretDistanceMm(double fret, double scaleLengthMm) { return scaleLengthMm * (1.0 - std::pow(2.0, -fret / 12.0)); }

}  // namespace fl
