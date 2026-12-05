#pragma once
// Plucked-string guitar voice based on extended Karplus-Strong synthesis.
//
// The built-in, freely distributable default sound. Per note: velocity- and
// pick-position-shaped noise excitation; a delay-line string loop with a
// two-tap loss filter and linear fractional delay, tuned by solving for the exact
// phase delay at the fundamental; two slightly detuned polarisations; string-
// and fret-dependent brightness and sustain; release when the note ends; body or
// pickup colouration per profile. A sampled voice can replace it behind
// GuitarVoice. References: Karplus & Strong (1983); Jaffe & Smith (1983).
//
// To sound less mechanical (round 3) every pluck is a little different, like a
// sample set played round-robin: the pick position, velocity, tuning (+-1.5 cents),
// brightness and sustain vary per note (ToneSettings::variation). The excitation
// blends a triangle (the string's shape when plucked with the flesh of a finger:
// round) with shaped noise (a pick or nail: bright), adds a short finger/pick
// transient, and the tone control moves the loop filter and the output low-pass
// together (round ... bright).

#include <string>
#include <vector>

#include "playback/performance.h"
#include "playback/sound.h"

namespace fl {

struct Resonance {
    double freqHz, q, gain;
};

struct GuitarProfile {
    std::string name;
    double t60LowS, t60HighS;   // sustain of the lowest / highest open string
    double fretDecayFactor;     // T60 multiplier per 12 frets up the neck
    double brightnessLow, brightnessHigh;  // loss-filter coefficient 0..0.5 (higher = darker)
    double pickPosition;        // fraction of the string length from the bridge
    double releaseS;            // T60 after the note is released
    double detuneCents;         // second polarisation
    double secondPolMix;
    std::vector<Resonance> body;
    double bodyMix = 0.0;
    double outputLowpassHz = 0.0;  // 0 = off
    double drive = 0.0;            // soft saturation (electric)
    double gain = 0.35;
};

const std::vector<GuitarProfile>& guitarProfiles();  // steel acoustic, clean electric, nylon

class KarplusStrongGuitar : public GuitarVoice {
public:
    explicit KarplusStrongGuitar(GuitarProfile profile, int sampleRate = 44100, unsigned seed = 7,
                                 ToneSettings tone = {});
    int sampleRate() const override { return sr_; }
    std::string name() const override { return profile_.name + " (built-in)"; }
    std::vector<float> renderNote(const PerformanceNote& note, int stringCount) const override;
    const GuitarProfile& profile() const { return profile_; }
    const ToneSettings& tone() const { return tone_; }

private:
    GuitarProfile profile_;
    ToneSettings tone_;
    int sr_;
    unsigned seed_;
};

}  // namespace fl
