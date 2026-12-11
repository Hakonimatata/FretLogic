#pragma once
// Sound settings for tab playback (an application preference, not part of a project):
// which guitar, its tone, and the reverb.
//
// The reverb is Freeverb (Jezar at Dreampoint, 2000, public domain): eight
// low-pass-feedback comb filters and four all-pass filters per channel, the right
// channel offset by 23 samples for stereo width, plus a pre-delay. It is applied
// offline to the rendered tab track, which becomes stereo.

#include <string>
#include <utility>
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
    // The amplitude envelope (playback/envelope_shape.h: ampEnvelope), drawn and dragged like
    // Serum's: every note fades in over A, holds for H, falls over D to the S level and stays
    // there until it ends; then the string's own damping (release) takes over. The defaults
    // change nothing: the guitar's natural pluck and ring.
    double envAttackMs = 0.0;    // 0 ... 2000
    double envHoldMs = 0.0;      // 0 ... 2000
    double envDecayMs = 600.0;   // 5 ... 8000
    double envSustain = 1.0;     // 0 ... 1 (level)
    double envAttackCurve = 0.0; // -1 ... 1: slow start ... fast start (Serum's bend)
    double envDecayCurve = 0.0;  // -1 ... 1: slow fall ... fast fall
    bool envelopeActive() const { return envAttackMs > 0.5 || envSustain < 0.999; }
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

// Clean effects between the guitar and the reverb (playback/effects.h), in this order:
// vibrato, tremolo, phaser, chorus, delay. Each has its own switch; rates are in Hz.
struct EffectSettings {
    bool vibrato = false;      // the pitch wavers, as with a vibrato unit (no dry signal)
    double vibratoRate = 5.5;  // 1 ... 10 Hz
    double vibratoDepth = 0.3; // 0 ... 1 = up to +-50 cents
    bool tremolo = false;      // the level pulses
    double tremoloRate = 5.0;  // 1 ... 12 Hz
    double tremoloDepth = 0.5; // 0 ... 1 (1 = down to silence)
    bool phaser = false;       // four swept all-pass stages: a moving, hollow whoosh
    double phaserRate = 0.35;  // 0.05 ... 3 Hz
    double phaserDepth = 0.7;  // 0 ... 1: how far the notches sweep
    double phaserFeedback = 0.4;  // 0 ... 0.9: how deep they cut
    bool chorus = false;       // a swept copy on each side: wider and shimmering
    double chorusRate = 0.7;   // 0.1 ... 5 Hz
    double chorusDepth = 0.5;  // 0 ... 1
    double chorusMix = 0.6;    // 0 ... 1 (1 = half dry, half chorus)
    bool delay = false;        // echoes (delayMode says how they sit in the stereo field)
    double delayMs = 360.0;    // 40 ... 1200 ms when not synced
    int delaySync = 0;         // 0 free (delayMs), else a note value of the tempo: delaySyncNames()
    double delayFeedback = 0.35;  // 0 ... 0.9: how long the echoes go on
    double delayMix = 0.25;    // 0 ... 1
    // delayModeNames(): 0 Mono (every echo in the middle), 1 Ping-pong (left, right, left ...),
    // 2 Stereo offset (the right side's echoes come delayOffset later: wide), 3 Tape (a mono
    // echo that wobbles a little, darker and softer on every repeat).
    int delayMode = 1;
    double delayOffset = 0.25; // Stereo offset: the right side's extra time, 0 ... 0.5 of the delay time
    double delayTone = 0.6;    // 0 dark ... 1 bright: the filter in the echo loop
    bool any() const { return vibrato || tremolo || phaser || chorus || delay; }
    bool operator==(const EffectSettings&) const = default;
};

struct EffectPreset {
    std::string name;
    EffectSettings settings;
};
const std::vector<EffectPreset>& effectPresets();  // Clean, Shimmer chorus, Vintage vibrato, ...

struct SoundSettings {
    int profile = 0;  // index into guitarProfiles()
    ToneSettings tone;
    EffectSettings effects;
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


// Every number in SoundSettings except the guitar (saved by name), with a stable key: the
// application settings ("playback/<key>") and saved sound presets use them, so a new
// setting needs one line here.
enum SoundPart { kSoundTone = 1, kSoundEffects = 2, kSoundReverb = 4, kSoundAll = 7 };
struct SoundField {
    const char* key;
    int part;  // SoundPart
    double (*get)(const SoundSettings&);
    void (*set)(SoundSettings&, double);
};
const std::vector<SoundField>& soundFields();
// The fields of `parts` as key -> value, and back (unknown keys are ignored, missing ones
// keep the value in `s`; values are clamped to their ranges by the panel, not here).
std::vector<std::pair<std::string, double>> soundValues(const SoundSettings& s, int parts = kSoundAll);
void setSoundValues(SoundSettings& s, const std::vector<std::pair<std::string, double>>& values, int parts = kSoundAll);

// Mono input -> interleaved stereo (dry + reverb), with a tail long enough for the room.
std::vector<float> applyReverb(const std::vector<float>& mono, int sampleRate, const ReverbSettings& r);
// The same for a stereo input (interleaved): the effects make the guitar stereo first. For a
// mono signal copied to both sides it gives exactly what applyReverb gives.
std::vector<float> applyReverbStereo(const std::vector<float>& stereo, int sampleRate, const ReverbSettings& r);
// Mono -> interleaved stereo without reverb.
std::vector<float> monoToStereo(const std::vector<float>& mono);

// The reverb's response to a click (interleaved stereo, dry click included), for the
// decay display in the Reverb panel.
std::vector<float> reverbImpulseResponse(const ReverbSettings& r, int sampleRate);
// Decay time of the reverb tail in seconds (RT60, extrapolated from the -5 ... -35 dB part
// of the tail's energy decay); 0 when the reverb is off.
double reverbDecayS(const ReverbSettings& r, int sampleRate = 22050);

}  // namespace fl
