#pragma once
// Sound settings for tab playback (an application preference, not part of a project):
// which guitar, its tone, and the reverb.
//
// The reverb is Freeverb (Jezar at Dreampoint, 2000, public domain): eight
// low-pass-feedback comb filters and four all-pass filters per channel, the right
// channel offset by 23 samples for stereo width, plus a pre-delay. It is applied
// offline to the rendered tab track, which becomes stereo.

#include <string>
#include <vector>

namespace fl {

struct ToneSettings {
    double tone = 0.0;       // -1 round / warm ... +1 bright
    double attack = 0.35;    // 0 soft finger (flesh) ... 1 pick or nail
    double body = 0.5;       // body resonance 0 ... 1
    double variation = 0.5;  // per-note randomness: no two plucks alike (0 = identical)
    double dynamics = 0.7;   // how much note velocity changes loudness and brightness
    double sustain = 1.0;    // sustain multiplier 0.5 ... 1.6
    // Organic playing (playback/humanize.h): string detune + pitch glide on the attack,
    // strum spread in chords, timing looseness. 0 = exact.
    double detune = 0.4;
    double strum = 0.5;
    double timing = 0.3;
    // How long a string keeps sounding after the note ends (damping), a multiplier of the
    // voice's own release: 0.25 (choked at once) ... 4 (rings on).
    double release = 1.0;
    bool operator==(const ToneSettings&) const = default;
};

struct ReverbSettings {
    double mix = 0.18;        // 0 = off ... 1 = very wet
    double size = 0.55;       // room size 0 ... 1
    double damping = 0.5;     // high-frequency damping 0 (bright) ... 1 (dark)
    double preDelayMs = 12.0; // 0 ... 100
    double width = 0.9;       // stereo width 0 ... 1
    bool enabled() const { return mix > 0.001; }
    bool operator==(const ReverbSettings&) const = default;
};

struct SoundSettings {
    int profile = 0;  // index into guitarProfiles()
    ToneSettings tone;
    ReverbSettings reverb;
    bool operator==(const SoundSettings&) const = default;
};

struct ReverbPreset {
    std::string name;
    ReverbSettings settings;
};
const std::vector<ReverbPreset>& reverbPresets();  // Off, Small room, Studio, Hall, Church

struct TonePreset {
    std::string name;
    ToneSettings settings;
};
const std::vector<TonePreset>& tonePresets();  // Balanced, Warm fingers, Round and soft, Bright pick, ...

// Mono input -> interleaved stereo (dry + reverb), with a tail long enough for the room.
std::vector<float> applyReverb(const std::vector<float>& mono, int sampleRate, const ReverbSettings& r);
// Mono -> interleaved stereo without reverb.
std::vector<float> monoToStereo(const std::vector<float>& mono);

// The reverb's response to a click (interleaved stereo, dry click included), for the
// decay display in the Reverb panel.
std::vector<float> reverbImpulseResponse(const ReverbSettings& r, int sampleRate);
// Decay time of the reverb tail in seconds (RT60, extrapolated from the -5 ... -35 dB part
// of the tail's energy decay); 0 when the reverb is off.
double reverbDecayS(const ReverbSettings& r, int sampleRate = 22050);

}  // namespace fl
