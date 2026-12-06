#include "tab/quantize.h"

#include <algorithm>
#include <cmath>

#include "guitar/fretboard.h"

namespace fl {

TempoChoice chooseTempo(const TempoEstimate& est, double tempoFromNotes, double firstNoteS) {
    TempoChoice c;
    double bpm = est.bpm > 0 ? est.bpm : (tempoFromNotes > 0 ? tempoFromNotes : 120.0);
    // Prefer a period consistent with the tracked beats when there are enough of them.
    if (est.beatTimes.size() >= 4) {
        const auto [period, offset] = fitConstantBeats(est.beatTimes);
        if (period > 0 && std::abs(60.0 / period - bpm) / bpm < 0.08) bpm = 60.0 / period;
    }
    c.bpm = bpm;
    const double period = 60.0 / bpm;
    double anchor = firstNoteS;
    if (!est.beatTimes.empty()) {
        // Phase from the tracked beats, then the beat nearest to the first note.
        const auto [p, offset] = est.beatTimes.size() >= 2 ? fitConstantBeats(est.beatTimes)
                                                            : std::pair<double, double>{period, est.beatTimes[0]};
        (void)p;
        const double k = std::round((firstNoteS - offset) / period);
        anchor = offset + k * period;
        if (anchor > firstNoteS + 0.5 * period) anchor -= period;
    }
    c.downbeatS = std::max(0.0, anchor);
    return c;
}

TempoMap buildTempoMap(const TempoChoice& choice, const std::vector<double>& trackedBeats, double durationS) {
    const double period = 60.0 / choice.bpm;
    if (choice.variable && trackedBeats.size() >= 4) {
        std::vector<double> beats;
        beats.push_back(choice.downbeatS);
        for (double b : trackedBeats)
            if (b > choice.downbeatS + 0.5 * period) beats.push_back(b);
        if (beats.size() >= 2) {
            // Bar 1 long before the first tracked beat (moved into a stretch the analysis did
            // not cover): even beats in between, never one beat that lasts for seconds.
            const double step = beats.size() >= 3 ? beats[2] - beats[1] : period;
            const double gap = beats[1] - beats[0];
            if (step > 0 && gap > 3.5 * step) {  // longer than any held (fermata) beat
                const long n = std::lround(gap / step);
                std::vector<double> fill;
                for (long k = 1; k < n; ++k) fill.push_back(beats[0] + gap * static_cast<double>(k) / static_cast<double>(n));
                beats.insert(beats.begin() + 1, fill.begin(), fill.end());
            }
        }
        double last = beats.back();
        const double lastPeriod = beats.size() >= 2 ? beats.back() - beats[beats.size() - 2] : period;
        while (last < durationS + lastPeriod) {
            last += lastPeriod;
            beats.push_back(last);
        }
        // Enforce strictly increasing beats with sane spacing.
        std::vector<double> clean{beats.front()};
        for (size_t i = 1; i < beats.size(); ++i)
            if (beats[i] - clean.back() > 0.2 * period) clean.push_back(beats[i]);
        if (clean.size() >= 2) return TempoMap(std::move(clean), choice.timeSignature);
    }
    return TempoMap::constant(choice.bpm, std::max(durationS, choice.downbeatS + 2 * period), choice.downbeatS,
                              choice.timeSignature);
}

std::vector<double> subdivideBeats(const std::vector<double>& beats, int parts) {
    std::vector<double> out;
    for (size_t i = 0; i + 1 < beats.size(); ++i)
        for (int k = 0; k < parts; ++k) out.push_back(beats[i] + (beats[i + 1] - beats[i]) * k / parts);
    if (!beats.empty()) out.push_back(beats.back());
    return out;
}

std::vector<double> thinBeats(const std::vector<double>& beats, int keepEvery, double anchorS) {
    if (beats.empty() || keepEvery <= 1) return beats;
    // Keep the beat nearest to the anchor (downbeat) and every n-th from there.
    size_t a = 0;
    for (size_t i = 1; i < beats.size(); ++i)
        if (std::abs(beats[i] - anchorS) < std::abs(beats[a] - anchorS)) a = i;
    std::vector<double> out;
    for (size_t i = a % static_cast<size_t>(keepEvery); i < beats.size(); i += static_cast<size_t>(keepEvery))
        out.push_back(beats[i]);
    return out;
}

Tick quantizeTick(double ticks, Tick grid) {
    return static_cast<Tick>(std::llround(ticks / static_cast<double>(grid))) * grid;
}

void sortNotes(std::vector<TabNote>& notes) {
    std::stable_sort(notes.begin(), notes.end(), [](const TabNote& a, const TabNote& b) {
        if (a.startTick != b.startTick) return a.startTick < b.startTick;
        return a.position.string < b.position.string;
    });
}

namespace {

void quantizeOne(TabNote& n, const TempoMap& tempo, Tick grid) {
    const Tick start = std::max<Tick>(0, quantizeTick(tempo.secondsToTicks(n.onsetS), grid));
    Tick end = quantizeTick(tempo.secondsToTicks(n.onsetS + n.durationS), grid);
    n.startTick = start;
    n.durationTicks = std::max(grid, end - start);
}

void limitMonophonic(std::vector<TabNote>& notes, Tick grid) {
    for (size_t i = 0; i + 1 < notes.size(); ++i) {
        const Tick next = notes[i + 1].startTick;
        if (next > notes[i].startTick && notes[i].endTick() > next) notes[i].durationTicks = next - notes[i].startTick;
        notes[i].durationTicks = std::max(notes[i].durationTicks, grid);
    }
}

// Notes plucked together are rarely exactly simultaneous (fingerstyle rolls: the
// thumb often leads the fingers by 50-60 ms; detection jitter). Onsets closer than
// kChordS share the start tick of the cluster's earliest note, so a chord is not
// split across two grid positions. Between kChordS and kRollS a note joins only if
// it is at least a minor third from every note in the cluster: closer intervals at
// that distance are a fast run, not a chord. (Benchmark: 45 ms -> F1 0.860, with
// rolls up to 65 ms -> 0.868.)
constexpr double kChordS = 0.045;
constexpr double kRollS = 0.065;
// A slow roll (arpeggiated chord, the wavy line in a tab) strums up across the
// strings: every note higher than the one before (at least a minor third above the
// lowest), not a pitch already in the chord, and every earlier note still ringing.
// How fast counts as "rolled" depends on the piece: a step may take up to 45 % of the
// typical time between note onsets (capped at 80-250 ms) and the whole roll 75 %
// (at most 350 ms). Three or more notes like that are one chord. In a fast piece
// an arpeggio pattern (p-i-m-a in 16ths) is slower than that relative to its own
// note rate and stays notes in sequence.
// (benchmark/loneliness: bars 1-4 are rolled chords spanning 150-300 ms, the bass
// often 150-230 ms before the treble notes, in a piece with ~0.5 s between onsets.)
// A bass note that leads a single melody note (thumb first, a common expressive
// habit in slow pieces) is a two-note roll when the melody note follows within 35 %
// of the typical onset gap (at most 150 ms) and is at least a fourth higher.
struct RollLimits {
    double step = 0.10, span = 0.30, pinch = 0.065;
};

RollLimits rollLimits(const std::vector<TabNote>& notes, const std::vector<size_t>& order) {
    std::vector<double> gaps;
    double last = -1.0;
    for (size_t k : order) {
        const double t = notes[k].onsetS;
        if (last >= 0 && t - last > kChordS) gaps.push_back(t - last);
        if (last < 0 || t - last > kChordS) last = t;
    }
    RollLimits r;
    if (gaps.size() < 8) return r;
    std::nth_element(gaps.begin(), gaps.begin() + static_cast<std::ptrdiff_t>(gaps.size() / 2), gaps.end());
    const double typical = gaps[gaps.size() / 2];
    r.step = std::clamp(0.45 * typical, 0.08, 0.25);
    r.span = std::clamp(0.75 * typical, 0.15, 0.35);
    r.pinch = std::clamp(0.35 * typical, kRollS, 0.15);
    return r;
}

// Extends the cluster order[i, j) with the notes of a slow upward roll; returns the new end.
size_t extendRoll(const std::vector<TabNote>& notes, const std::vector<size_t>& order, size_t i, size_t j,
                  const RollLimits& lim) {
    if (isLegato(notes[order[i]].technique)) return j;
    size_t e = j;
    int lowest = 1000;
    for (size_t k = i; k < j; ++k) lowest = std::min(lowest, notes[order[k]].pitch);
    while (e < order.size()) {
        const TabNote& n = notes[order[e]];
        const TabNote& prev = notes[order[e - 1]];
        if (isLegato(n.technique) || n.onsetS - prev.onsetS > lim.step || n.onsetS - notes[order[i]].onsetS > lim.span ||
            n.pitch < lowest + 3 || n.pitch <= prev.pitch)
            break;
        bool ok = true;
        for (size_t k = i; k < e; ++k) {
            const TabNote& o = notes[order[k]];
            if (o.pitch == n.pitch || o.onsetS + o.durationS < n.onsetS) ok = false;
        }
        if (!ok) break;
        ++e;
    }
    if (e - i >= 3) return e;
    if (j == i + 1 && e == j + 1) {  // bass leading one melody note
        const TabNote& a = notes[order[i]];
        const TabNote& b = notes[order[j]];
        if (b.onsetS - a.onsetS <= lim.pinch && b.pitch >= a.pitch + 5) return e;
    }
    return j;
}

void snapChords(std::vector<TabNote>& notes, const TempoMap& tempo, Tick grid) {
    std::vector<size_t> order(notes.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return notes[a].onsetS < notes[b].onsetS; });
    const RollLimits lim = rollLimits(notes, order);
    for (size_t i = 0; i < order.size();) {
        size_t j = i + 1;
        while (j < order.size()) {
            const TabNote& n = notes[order[j]];
            const double dt = n.onsetS - notes[order[i]].onsetS;
            if (dt >= kRollS) break;
            if (dt >= kChordS) {
                bool apart = true;
                for (size_t k = i; k < j; ++k)
                    if (std::abs(notes[order[k]].pitch - n.pitch) < 3) apart = false;
                if (!apart) break;
            }
            ++j;
        }
        j = extendRoll(notes, order, i, j, lim);
        if (j - i > 1) {
            const Tick start = std::max<Tick>(0, quantizeTick(tempo.secondsToTicks(notes[order[i]].onsetS), grid));
            for (size_t k = i; k < j; ++k) {
                TabNote& n = notes[order[k]];
                const Tick end = n.endTick();
                n.startTick = start;
                n.durationTicks = std::max(grid, end - start);
            }
        }
        i = j;
    }
}

// Notes played one after the other can land on the same grid position when they are
// faster than the grid (a hammer-on/pull-off figure in 32nds on a 16th grid). A
// legato note, or a note 1-4 semitones from one played more than kRollS earlier (a
// melodic step, not a chord - snapChords already joined real chords), moves half a
// grid step later so the sequence stays readable and keeps its order.
void separateSequential(std::vector<TabNote>& notes, Tick grid) {
    const Tick half = std::max<Tick>(1, grid / 2);
    std::vector<size_t> order(notes.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return notes[a].onsetS < notes[b].onsetS; });
    for (size_t oi : order) {
        TabNote& n = notes[oi];
        for (const TabNote& o : notes) {
            if (&o == &n || o.startTick != n.startTick || o.onsetS > n.onsetS - kRollS) continue;
            const int iv = std::abs(o.pitch - n.pitch);
            if (!isLegato(n.technique) && (iv == 0 || iv > 4)) continue;
            const Tick end = n.endTick();
            n.startTick += half;
            n.durationTicks = std::max(half, end - n.startTick);
            break;
        }
    }
}

void dedupe(std::vector<TabNote>& notes) {
    // Two detections snapped to the same tick and pitch are one note.
    std::vector<TabNote> out;
    for (auto& n : notes) {
        auto it = std::find_if(out.begin(), out.end(), [&](const TabNote& o) {
            return o.startTick == n.startTick && o.pitch == n.pitch;
        });
        if (it == out.end()) {
            out.push_back(n);
        } else if (n.confidence > it->confidence) {
            *it = n;
        }
    }
    notes = std::move(out);
}

}  // namespace

std::vector<TabNote> tabNotesFromDetected(const std::vector<DetectedNote>& detected, const TempoMap& tempo, Tick grid,
                                          const Instrument& inst, AnalysisMode mode) {
    std::vector<TabNote> notes;
    for (const DetectedNote& d : detected) {
        const auto cands = candidatePositions(d.pitch, inst);
        if (cands.empty()) continue;  // outside the instrument's range
        TabNote n;
        n.id = newId();
        n.pitch = d.pitch;
        n.position = cands.front();
        n.onsetS = d.onsetS;
        n.durationS = d.durationS();
        // Played dynamics from the audio when measured, else a guess from the model.
        n.velocity = d.velocity > 0 ? d.velocity : std::clamp(0.45 + 0.55 * d.amplitude, 0.3, 1.0);
        n.confidence = d.confidence;
        n.source = NoteSource::Detected;
        n.detectedId = d.id;
        n.technique = d.technique;
        if (isLegato(d.technique) && d.velocity <= 0) n.velocity *= 0.75;  // not plucked: softer attack
        quantizeOne(n, tempo, grid);
        notes.push_back(n);
    }
    snapChords(notes, tempo, grid);
    separateSequential(notes, grid);
    sortNotes(notes);
    dedupe(notes);
    if (mode == AnalysisMode::Monophonic) limitMonophonic(notes, grid);
    return notes;
}

void requantize(std::vector<TabNote>& notes, const TempoMap& tempo, Tick grid, AnalysisMode mode) {
    for (TabNote& n : notes) quantizeOne(n, tempo, grid);
    snapChords(notes, tempo, grid);
    separateSequential(notes, grid);
    sortNotes(notes);
    if (mode == AnalysisMode::Monophonic) limitMonophonic(notes, grid);
}

}  // namespace fl
