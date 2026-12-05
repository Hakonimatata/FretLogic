#include "analysis/note_cleanup.h"

#include <algorithm>
#include <cmath>

#include "analysis/techniques.h"

namespace fl {

namespace {

constexpr double kSimultaneousS = 0.035;  // onsets closer than this are "at the same time"
constexpr int kOvertoneIntervals[] = {12, 19, 24, 28, 31};

struct Work {
    RawNote n;
    bool dropped = false;
    std::vector<int> alternatives;
};

bool sounding(const RawNote& n, double t) { return n.startS <= t + kSimultaneousS && n.endS > t; }

// Minimum note activation at a pitch between two times (continuity of a ringing note).
double minActivation(const Activations& acts, int pitch, double t0, double t1) {
    const int p = pitch - kBasicPitchMidiOffset;
    if (p < 0 || p >= kBasicPitchPitches) return 0.0;
    double m = 1.0;
    bool any = false;
    for (int f = 0; f < acts.frames; ++f) {
        const double t = acts.times[static_cast<size_t>(f)];
        if (t < t0) continue;
        if (t > t1) break;
        m = std::min(m, static_cast<double>(acts.noteAt(f, p)));
        any = true;
    }
    return any ? m : 0.0;
}

}  // namespace

double noteConfidence(double amplitude, double onsetStrength, bool ambiguous) {
    double c = 0.55 * std::min(1.0, amplitude / 0.6) + 0.45 * std::min(1.0, onsetStrength / 0.9);
    if (onsetStrength <= 0.0) c *= 0.7;  // recovered without a model onset
    if (ambiguous) c *= 0.75;
    return std::clamp(c, 0.0, 1.0);
}

std::vector<DetectedNote> cleanupNotes(std::vector<RawNote> raw, const Activations& acts,
                                       const CleanupSettings& st, const std::vector<float>* audio,
                                       std::vector<RemovedNote>* removed) {
    auto record = [&](const RawNote& n, RemovedNote::Reason r, int other) {
        if (removed) removed->push_back(RemovedNote{n, r, other});
    };
    auto jump = [&](int from, int to, double t) {
        return audio ? energyJump(*audio, kBasicPitchSampleRate, from, to, t) : 0.0;
    };
    std::sort(raw.begin(), raw.end(), [](const RawNote& a, const RawNote& b) { return a.startS < b.startS; });
    std::vector<Work> w;
    for (const RawNote& n : raw)
        if (n.pitch >= st.minPitch && n.pitch <= st.maxPitch) w.push_back(Work{n, false, {}});
    if (st.passthrough) {
        // No rules: the notes of a model that needs no Basic Pitch clean-up.
        std::vector<DetectedNote> out;
        for (const Work& x : w) {
            DetectedNote d;
            d.id = newId();
            d.onsetS = x.n.startS;
            d.offsetS = x.n.endS;
            d.pitch = x.n.pitch;
            d.amplitude = x.n.amplitude;
            d.onsetStrength = x.n.onsetStrength;
            d.confidence = x.n.confidence >= 0.0 ? std::clamp(x.n.confidence, 0.0, 1.0)
                                                 : noteConfidence(x.n.amplitude, x.n.onsetStrength, false);
            out.push_back(std::move(d));
        }
        return out;
    }

    // The sounding lower note that h is an overtone of (nullptr if none).
    auto overtoneOf = [&](const Work& h) -> const Work* {
        for (const Work& f : w) {
            if (&f == &h || f.dropped || f.n.pitch >= h.n.pitch) continue;
            const int interval = h.n.pitch - f.n.pitch;
            if (std::find(std::begin(kOvertoneIntervals), std::end(kOvertoneIntervals), interval) ==
                std::end(kOvertoneIntervals))
                continue;
            if (!sounding(f.n, h.n.startS)) continue;
            const bool startedTogether = std::abs(h.n.startS - f.n.startS) < 0.06 || h.n.onsetStrength <= 0.0;
            if (!startedTogether) continue;
            const double ratio = h.n.amplitude / std::max(1e-6, f.n.amplitude);
            const bool octave = interval == 12;
            const double limit = st.mode == AnalysisMode::Monophonic ? (octave ? 1.25 : 1.6)
                                                                     : (octave ? st.overtoneOctaveRatio : st.overtoneOtherRatio);
            if (ratio < limit) return &f;
        }
        return nullptr;
    };

    // 1) Re-onsets of a note that is still ringing.
    for (size_t i = 0; i < w.size(); ++i) {
        if (w[i].dropped) continue;
        for (size_t j = i + 1; j < w.size(); ++j) {
            Work& later = w[j];
            if (later.dropped || later.n.pitch != w[i].n.pitch) continue;
            if (later.n.startS > w[i].n.endS + 0.03) break;
            // A note that will be removed as an overtone cannot absorb a real re-pluck
            // (E3 plucked while the E2 bass, and its E3 overtone, still ring).
            if (overtoneOf(w[i]) && !overtoneOf(later)) break;
            // Was another (different-pitch) note plucked at the same moment with a stronger onset?
            bool causedByOther = false;
            for (const Work& o : w)
                if (!o.dropped && o.n.pitch != later.n.pitch && std::abs(o.n.startS - later.n.startS) < kSimultaneousS &&
                    o.n.onsetStrength >= 0.8 * later.n.onsetStrength)
                    causedByOther = true;
            const bool continuous =
                minActivation(acts, later.n.pitch, w[i].n.startS + 0.02, later.n.startS) > 0.35;
            const bool weak = later.n.onsetStrength < 0.6;
            // A second onset of the same pitch very soon after the first, with nothing
            // else plucked at that moment, is the model splitting one note (a string
            // cannot be re-plucked that fast in fingerstyle without a tremolo).
            bool otherOnset = false;
            for (const Work& o : w)
                if (!o.dropped && o.n.pitch != later.n.pitch && std::abs(o.n.startS - later.n.startS) < kSimultaneousS)
                    otherOnset = true;
            const bool split = !otherOnset && later.n.startS - w[i].n.startS < st.splitS;
            // The audio decides when available: a re-plucked string's energy jumps.
            if (audio && st.repluckJump > 0 && jump(later.n.pitch, later.n.pitch, later.n.startS) > st.repluckJump)
                continue;
            if ((causedByOther && later.n.onsetStrength < st.repluckOnset) || (continuous && weak) || split) {
                w[i].n.endS = std::max(w[i].n.endS, later.n.endS);
                later.dropped = true;
                record(later.n, RemovedNote::Reason::ReOnset, w[i].n.pitch);
            }
        }
    }

    // 2) Overtones reported as separate notes.
    for (Work& h : w) {
        if (h.dropped) continue;
        if (const Work* f = overtoneOf(h)) {
            h.dropped = true;
            record(h.n, RemovedNote::Reason::Overtone, f->n.pitch);
            const double ratio = h.n.amplitude / std::max(1e-6, f->n.amplitude);
            if (h.n.pitch - f->n.pitch == 12 && ratio > 0.75) {
                // Strong octave: keep it as an alternative interpretation of the fundamental.
                const_cast<Work*>(f)->alternatives.push_back(h.n.pitch);
            }
        }
    }

    std::vector<Work> kept;
    for (Work& x : w)
        if (!x.dropped) kept.push_back(std::move(x));

    // 2b) Repeated notes merged by the model: split where the same pitch is plucked
    // again. Candidates are the onsets of other notes (fingerstyle re-plucks an inner
    // voice together with the melody or bass).
    if (audio && st.repluckJump > 0 && st.mode == AnalysisMode::Polyphonic) {
        std::vector<double> onsets;
        for (const Work& x : kept) onsets.push_back(x.n.startS);
        std::sort(onsets.begin(), onsets.end());
        std::vector<Work> extra;
        for (Work& x : kept) {
            double start = x.n.startS;
            for (double t : onsets) {
                if (t < start + 0.10 || t > x.n.endS - 0.06) continue;
                if (jump(x.n.pitch, x.n.pitch, t) <= st.repluckJump) continue;
                Work part = x;
                part.n.startS = t;
                const int p = x.n.pitch - kBasicPitchMidiOffset;
                double on = 0.0;
                for (int f = std::max(0, acts.frameAt(t) - 2); f < std::min(acts.frames, acts.frameAt(t) + 3); ++f)
                    on = std::max(on, static_cast<double>(acts.onsetAt(f, p)));
                part.n.onsetStrength = on;
                part.alternatives.clear();
                extra.push_back(part);
                // The earlier part ends here; later candidates split the new part.
                if (extra.size() >= 2 && extra[extra.size() - 2].n.pitch == x.n.pitch &&
                    extra[extra.size() - 2].n.startS >= start && extra[extra.size() - 2].n.startS < t)
                    extra[extra.size() - 2].n.endS = t;
                else
                    x.n.endS = t;
                start = t;
            }
        }
        for (Work& e : extra) kept.push_back(std::move(e));
        std::sort(kept.begin(), kept.end(), [](const Work& a, const Work& b) { return a.n.startS < b.n.startS; });
    }

    // 3) Monophonic: one note at a time.
    if (st.mode == AnalysisMode::Monophonic) {
        std::vector<Work> mono;
        for (size_t i = 0; i < kept.size();) {
            size_t j = i + 1;
            while (j < kept.size() && kept[j].n.startS - kept[i].n.startS < kSimultaneousS) ++j;
            size_t best = i;
            auto score = [](const RawNote& n) { return n.amplitude * (n.onsetStrength + 0.3); };
            for (size_t k = i + 1; k < j; ++k)
                if (score(kept[k].n) > score(kept[best].n)) best = k;
            Work chosen = kept[best];
            for (size_t k = i; k < j; ++k)
                if (k != best && score(kept[k].n) > 0.7 * score(chosen.n)) chosen.alternatives.push_back(kept[k].n.pitch);
            mono.push_back(std::move(chosen));
            i = j;
        }
        for (size_t i = 0; i + 1 < mono.size(); ++i)
            mono[i].n.endS = std::min(mono[i].n.endS, mono[i + 1].n.startS);
        kept = std::move(mono);
    }

    std::vector<DetectedNote> out;
    for (const Work& x : kept) {
        if (st.mode == AnalysisMode::Polyphonic && x.n.onsetStrength <= 0.0 &&
            x.n.amplitude < st.minAmplitudeWithoutOnset) {
            // ... unless it takes over from a nearby pitch: a hammer-on or pull-off
            // has no pluck, so it often has no model onset either.
            bool legatoCandidate = false;
            for (const Work& o : kept) {
                const int iv = std::abs(o.n.pitch - x.n.pitch);
                if (iv >= 1 && iv <= 3 && o.n.startS < x.n.startS - 0.03 && o.n.endS > x.n.startS - 0.06 &&
                    o.n.endS < x.n.startS + 0.15)
                    legatoCandidate = true;
            }
            if (!legatoCandidate) {
                record(x.n, RemovedNote::Reason::NoOnset, 0);
                continue;
            }
        }
        if (x.n.soft && audio && st.softJump > 0 && jump(x.n.pitch, x.n.pitch, x.n.startS) < st.softJump) {
            record(x.n, RemovedNote::Reason::SoftNoJump, 0);
            continue;
        }
        if (x.n.endS - x.n.startS < st.minNoteS) {
            record(x.n, RemovedNote::Reason::TooShort, 0);
            continue;
        }
        DetectedNote d;
        d.id = newId();
        d.onsetS = x.n.startS;
        d.offsetS = x.n.endS;
        d.pitch = x.n.pitch;
        d.amplitude = x.n.amplitude;
        d.onsetStrength = x.n.onsetStrength;
        d.alternativePitches = x.alternatives;
        std::sort(d.alternativePitches.begin(), d.alternativePitches.end());
        d.alternativePitches.erase(std::unique(d.alternativePitches.begin(), d.alternativePitches.end()),
                                   d.alternativePitches.end());
        d.confidence = noteConfidence(x.n.amplitude, x.n.onsetStrength, !d.alternativePitches.empty());
        out.push_back(std::move(d));
    }
    return out;
}

}  // namespace fl
