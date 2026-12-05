#include "tab/pattern_fill.h"

#include <algorithm>
#include <cmath>
#include <map>

#include "analysis/techniques.h"
#include "guitar/fretboard.h"

namespace fl {

namespace {

struct Slot {
    int pitch = 0;
    long pos = 0;  // 16ths from the bar start
    size_t note = 0;
};

const Slot* find(const std::vector<Slot>& bar, int pitch, long pos) {
    for (const Slot& s : bar)
        if (s.pitch == pitch && std::abs(s.pos - pos) <= 1) return &s;
    return nullptr;
}

double similarity(const std::vector<Slot>& a, const std::vector<Slot>& b) {
    int common = 0;
    for (const Slot& s : a) common += find(b, s.pitch, s.pos) ? 1 : 0;
    const int uni = static_cast<int>(a.size() + b.size()) - common;
    return uni > 0 ? static_cast<double>(common) / uni : 0.0;
}

double levelDb(double energy, double windowS) { return 10.0 * std::log10(energy / windowS + 1e-12); }

template <typename T>
T median(std::vector<T> v) {
    if (v.empty()) return T{};
    std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2), v.end());
    return v[v.size() / 2];
}

}  // namespace

std::vector<PatternCandidate> patternCandidates(const std::vector<TabNote>& notes, const TempoMap& map,
                                                const std::vector<float>& audio, int sampleRate, double audioStartS,
                                                double fromS, double toS, const PatternFillSettings& s,
                                                const Activations* acts) {
    std::vector<PatternCandidate> out;
    const Tick barLen = map.timeSignature().ticksPerBar();
    const Tick sixteenth = kPPQ / 4;
    if (barLen <= 0 || notes.empty() || audio.empty() || sampleRate <= 0) return out;
    std::map<long, std::vector<Slot>> bars;
    for (size_t i = 0; i < notes.size(); ++i) {
        const Tick t = notes[i].startTick;
        const long bar = static_cast<long>(std::floor(static_cast<double>(t) / barLen));
        bars[bar].push_back({notes[i].pitch, std::lround(static_cast<double>(t - bar * barLen) / sixteenth), i});
    }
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
    // Harmonic energy at a recording time (seconds).
    auto energy = [&](int pitch, double t0, double t1) {
        return harmonicEnergy(audio, sampleRate, pitch, t0 - audioStartS, t1 - audioStartS);
    };
    constexpr double kWin = 0.05;
    for (const auto& [bar, others] : similar) {
        if (static_cast<int>(others.size()) < s.minRepeats) continue;
        const std::vector<Slot>& here = bars[bar];
        std::vector<std::pair<int, long>> seen;  // (pitch, pos) already considered for this bar
        for (long o : others) {
            for (const Slot& slot : bars[o]) {
                if (find(here, slot.pitch, slot.pos)) continue;
                if (std::any_of(seen.begin(), seen.end(), [&](const auto& k) {
                        return k.first == slot.pitch && std::abs(k.second - slot.pos) <= 1;
                    }))
                    continue;
                seen.emplace_back(slot.pitch, slot.pos);
                PatternCandidate c;
                c.pitch = slot.pitch;
                c.repeats = static_cast<int>(others.size());
                std::vector<Tick> durations;
                std::vector<double> refLevels;
                for (long q : others) {
                    if (const Slot* m = find(bars[q], slot.pitch, slot.pos)) {
                        ++c.with;
                        const TabNote& n = notes[m->note];
                        durations.push_back(n.durationTicks);
                        refLevels.push_back(levelDb(energy(n.pitch, n.onsetS + 0.01, n.onsetS + 0.01 + kWin), kWin));
                    }
                }
                if (c.with < s.minRepeats || c.with < s.minSupport * static_cast<double>(c.repeats) - 1e-9) continue;
                c.tick = bar * barLen + slot.pos * sixteenth;
                const double expected = map.ticksToSeconds(static_cast<double>(c.tick));
                if (expected < fromS || expected >= toS) continue;
                c.durationTicks = std::max<Tick>(sixteenth, median(durations));
                c.refLevelDb = median(refLevels);
                // The player is rarely exactly on the grid: take the steepest rise near it.
                c.timeS = expected;
                c.rise = -1.0;
                for (double off : {-0.04, -0.02, 0.0, 0.02, 0.04}) {
                    const double t = expected + off;
                    const double before = energy(c.pitch, t - 0.06, t - 0.01);
                    const double after = energy(c.pitch, t + 0.01, t + 0.01 + kWin);
                    const double rise = after / std::max(1e-9, before);
                    if (rise > c.rise) {
                        c.rise = rise;
                        c.timeS = t;
                        c.levelDb = levelDb(after, kWin);
                    }
                }
                // An overtone of a note struck at the same time rises with it.
                for (const TabNote& n : notes) {
                    const int iv = c.pitch - n.pitch;
                    if (std::abs(n.onsetS - c.timeS) < 0.08 && (iv == 12 || iv == 19 || iv == 24)) c.overtone = true;
                }
                if (acts && acts->frames > 0) {
                    const int p = c.pitch - 21;  // Basic Pitch bin
                    if (p >= 0 && p < kBasicPitchPitches) {
                        const int f0 = acts->frameAt(c.timeS - audioStartS);
                        double on = 0, sum = 0;
                        int n = 0;
                        for (int f = std::max(0, f0 - 3); f <= std::min(acts->frames - 1, f0 + 3); ++f)
                            on = std::max(on, static_cast<double>(acts->onsetAt(f, p)));
                        for (int f = f0; f < std::min(acts->frames, f0 + 9); ++f, ++n) sum += acts->noteAt(f, p);
                        c.modelOnset = on;
                        c.modelFrame = n > 0 ? sum / n : 0.0;
                    }
                }
                c.accepted = !c.overtone && c.rise >= s.minRise && c.levelDb >= c.refLevelDb - s.maxLevelDropDb;
                if (c.modelFrame >= 0 && c.modelFrame < s.minModelFrame) c.accepted = false;
                out.push_back(c);
            }
        }
    }
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.tick < b.tick; });
    return out;
}

int fillFromPatterns(Project& p, const std::vector<float>& audio, int sampleRate, double audioStartS, double fromS,
                     double toS, const PatternFillSettings& s, const Activations* acts) {
    const std::vector<PatternCandidate> cands =
        patternCandidates(p.notes, p.tempoMap, audio, sampleRate, audioStartS, fromS, toS, s, acts);
    int added = 0;
    for (const PatternCandidate& c : cands) {
        if (!c.accepted) continue;
        const auto pos = candidatePositions(c.pitch, p.instrument);
        if (pos.empty()) continue;
        TabNote n;
        n.id = newId();
        n.pitch = c.pitch;
        n.position = pos.front();  // the caller re-fingers
        n.startTick = c.tick;
        n.durationTicks = c.durationTicks;
        n.onsetS = c.timeS;
        n.durationS = p.tempoMap.ticksToSeconds(static_cast<double>(c.tick + c.durationTicks)) -
                      p.tempoMap.ticksToSeconds(static_cast<double>(c.tick));
        n.velocity = 0.6;
        n.confidence = s.confidence;
        n.source = NoteSource::Detected;
        p.notes.push_back(n);
        ++added;
    }
    return added;
}

}  // namespace fl
