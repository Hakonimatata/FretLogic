#include "analysis/techniques.h"

#include <algorithm>
#include <cmath>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace fl {

double attackStrength(const OnsetEnvelope& env, double t) {
    if (env.values.empty() || env.frameRate <= 0) return 0.0;
    const long a = std::max(0L, std::lround((t - 0.03) * env.frameRate));
    const long b = std::min(static_cast<long>(env.values.size()) - 1, std::lround((t + 0.05) * env.frameRate));
    double m = 0.0;
    for (long i = a; i <= b; ++i) m = std::max(m, static_cast<double>(env.values[static_cast<size_t>(i)]));
    return m;
}

double harmonicEnergy(const std::vector<float>& audio, int sampleRate, int pitch, double t0, double t1) {
    const long a = std::max(0L, std::lround(t0 * sampleRate));
    const long b = std::min(static_cast<long>(audio.size()), std::lround(t1 * sampleRate));
    if (b - a < 16) return 0.0;
    const double f0 = 440.0 * std::pow(2.0, (pitch - 69) / 12.0);
    double total = 0.0;
    for (int k = 1; k <= 4; ++k) {
        const double f = f0 * k;
        if (f >= 0.45 * sampleRate) break;
        const double w = 2.0 * M_PI * f / sampleRate;
        const double coeff = 2.0 * std::cos(w);
        double s1 = 0, s2 = 0;
        const long n = b - a;
        for (long i = 0; i < n; ++i) {
            const double hann = 0.5 - 0.5 * std::cos(2.0 * M_PI * static_cast<double>(i) / static_cast<double>(n - 1));
            const double s0 = hann * audio[static_cast<size_t>(a + i)] + coeff * s1 - s2;
            s2 = s1;
            s1 = s0;
        }
        total += (s1 * s1 + s2 * s2 - coeff * s1 * s2) / k;  // weight the fundamental most
    }
    return total;
}

double energyJump(const std::vector<float>& audio, int sampleRate, int fromPitch, int toPitch, double onsetS) {
    const double before = harmonicEnergy(audio, sampleRate, fromPitch, onsetS - 0.06, onsetS - 0.01);
    const double after = harmonicEnergy(audio, sampleRate, toPitch, onsetS + 0.015, onsetS + 0.065);
    return after / std::max(1e-9, before);
}

int glideFrames(const Activations& acts, int fromPitch, int toPitch, double t0, double t1, double salience) {
    if (acts.contour.empty() || fromPitch == toPitch) return 0;
    const int lo = std::min(fromPitch, toPitch), hi = std::max(fromPitch, toPitch);
    const int b0 = std::max(0, (lo - kBasicPitchMidiOffset) * 3 - 2);
    const int b1 = std::min(kBasicPitchContourBins - 1, (hi - kBasicPitchMidiOffset) * 3 + 2);
    int count = 0;
    for (int f = acts.frameAt(t0); f < acts.frames && acts.times[static_cast<size_t>(f)] <= t1; ++f) {
        int best = b0;
        float v = -1.f;
        for (int b = b0; b <= b1; ++b)
            if (acts.contourAt(f, b) > v) {
                v = acts.contourAt(f, b);
                best = b;
            }
        const double q = kBasicPitchMidiOffset + best / 3.0;
        if (v >= salience && q > lo + 0.6 && q < hi - 0.6) ++count;
    }
    return count;
}

namespace {

double meanNote(const Activations& acts, int pitch, double t0, double t1) {
    const int p = pitch - kBasicPitchMidiOffset;
    if (acts.frames == 0 || p < 0 || p >= kBasicPitchPitches) return 0.0;
    double sum = 0.0;
    int n = 0;
    for (int f = acts.frameAt(t0); f < acts.frames && acts.times[static_cast<size_t>(f)] <= t1; ++f, ++n)
        sum += acts.noteAt(f, p);
    return n ? sum / n : 0.0;
}

double maxOnset(const Activations& acts, int pitch, double t0, double t1) {
    const int p = pitch - kBasicPitchMidiOffset;
    if (acts.frames == 0 || p < 0 || p >= kBasicPitchPitches) return 0.0;
    double m = 0.0;
    for (int f = acts.frameAt(t0); f < acts.frames && acts.times[static_cast<size_t>(f)] <= t1; ++f)
        m = std::max(m, static_cast<double>(acts.onsetAt(f, p)));
    return m;
}

// Mean (or max) of a guitar-model roll for a pitch over [t0, t1].
double rollStat(const GuitarRolls& r, const std::vector<float>& roll, int pitch, double t0, double t1, bool takeMax) {
    const int p = pitch - kGuitarModelMidiOffset;
    if (r.frames == 0 || p < 0 || p >= kGuitarModelPitches) return 0.0;
    const int a = std::max(0, static_cast<int>(std::lround(t0 * kGuitarModelFps)));
    const int b = std::min(r.frames - 1, static_cast<int>(std::lround(t1 * kGuitarModelFps)));
    double acc = 0.0;
    int n = 0;
    for (int f = a; f <= b; ++f, ++n) {
        const double v = r.at(roll, f, p);
        acc = takeMax ? std::max(acc, v) : acc + v;
    }
    return takeMax || n == 0 ? acc : acc / n;
}

}  // namespace

std::vector<LegatoCandidate> legatoCandidates(std::vector<DetectedNote>& notes, const Activations& acts,
                                              const OnsetEnvelope& env, const TechniqueSettings& st,
                                              const std::vector<float>* audio22k, const GuitarRolls* rolls) {
    std::sort(notes.begin(), notes.end(), [](const DetectedNote& a, const DetectedNote& b) { return a.onsetS < b.onsetS; });
    for (DetectedNote& n : notes) n.pluck = attackStrength(env, n.onsetS);
    std::vector<LegatoCandidate> out;
    if (notes.size() < 4) return out;
    std::vector<double> plucks;
    for (const DetectedNote& n : notes) plucks.push_back(n.pluck);
    std::nth_element(plucks.begin(), plucks.begin() + static_cast<long>(plucks.size() / 2), plucks.end());
    const double median = std::max(1e-6, plucks[plucks.size() / 2]);

    for (size_t i = 0; i < notes.size(); ++i) {
        const DetectedNote& n = notes[i];
        // Plucked together with another note?
        // Overtones of the note itself (octave, twelfth...) start with it and do not count.
        bool chord = false;
        for (size_t k = 0; k < notes.size() && !chord; ++k) {
            const DetectedNote& o = notes[k];
            if (k == i || std::abs(o.onsetS - n.onsetS) >= st.chordS) continue;
            const int iv = o.pitch - n.pitch;
            const bool overtone = iv == 12 || iv == 19 || iv == 24 || iv == 28;
            if (!overtone && o.onsetStrength >= st.chordOnsetMin) chord = true;
        }
        if (chord) continue;
        // Source: a recent note close in pitch that ends around this onset.
        long src = -1;
        double bestScore = 1e9;
        for (size_t j = 0; j < i; ++j) {
            const DetectedNote& m = notes[j];
            const int d = std::abs(m.pitch - n.pitch);
            if (d == 0 || d > st.maxSlideInterval) continue;
            if (m.onsetS > n.onsetS - 0.04 || n.onsetS - m.onsetS > 1.5) continue;
            if (std::abs(m.offsetS - n.onsetS) > st.handoverS) continue;
            const double score = d + 4.0 * std::abs(m.offsetS - n.onsetS);
            if (score < bestScore) {
                bestScore = score;
                src = static_cast<long>(j);
            }
        }
        bool loose = false;
        if (src < 0 && st.looseHandoverS > 0 && audio22k) {
            // The latest close note that ends within looseHandoverS (before or after).
            for (size_t j = 0; j < i; ++j) {
                const DetectedNote& m = notes[j];
                const int d = std::abs(m.pitch - n.pitch);
                if (d == 0 || d > st.maxLegatoInterval) continue;
                if (m.onsetS > n.onsetS - 0.04 || n.onsetS - m.onsetS > 1.5) continue;
                if (std::abs(m.offsetS - n.onsetS) > st.looseHandoverS) continue;
                if (src < 0 || m.onsetS > notes[static_cast<size_t>(src)].onsetS) src = static_cast<long>(j);
            }
            loose = src >= 0;
        }
        if (src < 0) continue;
        const DetectedNote& s = notes[static_cast<size_t>(src)];
        const double t = n.onsetS;
        LegatoCandidate c;
        c.note = i;
        c.source = static_cast<size_t>(src);
        c.looseHandover = loose;
        c.interval = std::abs(s.pitch - n.pitch);
        c.attack = n.pluck / median;
        c.glide = glideFrames(acts, s.pitch, n.pitch, std::max(s.onsetS, t - 0.15), t + 0.03, st.slideSalience);
        c.bpOnset = maxOnset(acts, n.pitch, t - 0.03, t + 0.05);
        c.bpSourceBefore = meanNote(acts, s.pitch, t - 0.08, t - 0.02);
        c.bpSourceAfter = meanNote(acts, s.pitch, t + 0.03, t + 0.09);
        if (audio22k) {
            c.jump = energyJump(*audio22k, kBasicPitchSampleRate, s.pitch, n.pitch, t);
            const double before = harmonicEnergy(*audio22k, kBasicPitchSampleRate, s.pitch, t - 0.06, t - 0.01);
            const double after = harmonicEnergy(*audio22k, kBasicPitchSampleRate, s.pitch, t + 0.015, t + 0.065);
            c.sourceDecay = after / std::max(1e-9, before);
        }
        if (rolls && rolls->frames > 0) {
            c.gOnset = rollStat(*rolls, rolls->onset, n.pitch, t - 0.03, t + 0.03, true);
            c.gVelocity = rollStat(*rolls, rolls->velocity, n.pitch, t - 0.01, t + 0.01, true);
            c.gSourceVelocity = rollStat(*rolls, rolls->velocity, s.pitch, s.onsetS - 0.01, s.onsetS + 0.01, true);
            c.gSourceAfter = rollStat(*rolls, rolls->frame, s.pitch, t + 0.03, t + 0.09, false);
            c.gNewBefore = rollStat(*rolls, rolls->frame, n.pitch, t - 0.08, t - 0.02, false);
        }
        out.push_back(c);
    }
    return out;
}

void detectTechniques(std::vector<DetectedNote>& notes, const Activations& acts, const OnsetEnvelope& env,
                      const TechniqueSettings& st, const std::vector<float>* audio22k, const GuitarRolls* rolls) {
    const std::vector<LegatoCandidate> cands = legatoCandidates(notes, acts, env, st, audio22k, rolls);
    for (DetectedNote& n : notes) {
        n.technique = Technique::None;
        n.fromPitch = 0;
    }
    for (const LegatoCandidate& c : cands) {
        DetectedNote& n = notes[c.note];
        const DetectedNote& src = notes[c.source];
        const bool continuous = st.continuityMax <= 0 || !audio22k || c.jump < st.continuityMax;
        if (!c.looseHandover && continuous && c.interval >= 2 && c.glide >= st.slideMinFrames &&
            c.attack < st.legatoAttackRatio) {
            n.technique = Technique::Slide;
        } else if (c.interval <= st.maxLegatoInterval) {
            // With audio: the combined legato score. Without: the attack alone.
            const double minScore = c.looseHandover ? st.looseScoreMin : st.legatoScoreMin;
            const bool legato = audio22k ? legatoScore(c) > minScore && c.attack < st.legatoAttackMax
                                         : c.attack < st.legatoAttackRatio && n.onsetStrength < st.legatoOnsetMax;
            if (legato) n.technique = n.pitch > src.pitch ? Technique::HammerOn : Technique::PullOff;
        }
        if (n.technique != Technique::None) n.fromPitch = src.pitch;
    }
}

double legatoScore(const LegatoCandidate& c) {
    const double jump = std::log10(std::clamp(c.jump, 0.01, 1000.0));
    double z = -1.3 - 1.7 * jump;
    if (c.interval == 1)
        z += 3.1;  // a semitone: the 50 ms analysis cannot separate the two pitches' energy
    else
        z -= 1.5 * std::log10(std::clamp(c.sourceDecay, 0.05, 1000.0));  // below 0.05 the 50 ms windows leak
    return z;
}

}  // namespace fl
