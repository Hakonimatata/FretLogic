#pragma once
// A minimal SoundFont 2 reader and a sampled guitar voice built on it.
//
// Reads the parts of an SF2 file a one-shot instrument player needs: presets, their
// instrument zones (key and velocity ranges), 16-bit samples with loop points, tuning
// (root key, coarse/fine tune, pitch correction, scale tuning), attenuation, the
// volume envelope (delay, attack, hold, decay, sustain, release, key-to-hold/decay
// scaling), the low-pass filter with the modulation envelope that sweeps it, and the
// sample modes (loop or not). Preset zone generators are added to instrument zone
// generators and global zones supply defaults, as the SF2.04 specification says.
// Modulators are read too: the ones driven by note-on velocity or key number (fixed for a
// note) are evaluated per note for the filter generators. GeneralUser's steel guitars
// need them: their filter sits at 495 Hz and only velocity opens it, through the
// modulation envelope, so without them the guitar sounded muffled. Velocity-to-volume
// modulators are not applied: velocity follows the KS voice (ToneSettings::dynamics).
//
// The default bank is GeneralUser GS by S. Christian Collins (free to use, also in
// software; see resources/soundfonts/README.md). tools/fetch_soundfont.sh downloads it.

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "playback/performance.h"
#include "playback/sound.h"

namespace fl {

struct SfSample {
    std::string name;
    uint32_t start = 0, end = 0, loopStart = 0, loopEnd = 0;  // indices into SoundFont::data
    int sampleRate = 44100;
    int originalPitch = 60;
    int pitchCorrection = 0;  // cents
};

// An SF2 modulator: amount × source × amount source, added to generator `dest`.
struct SfModulator {
    uint16_t src = 0, dest = 0, amountSrc = 0, transform = 0;
    int16_t amount = 0;
    bool sameKind(const SfModulator& o) const {
        return src == o.src && dest == o.dest && amountSrc == o.amountSrc && transform == o.transform;
    }
};

// The value of a modulator for a note: its sources read the note-on velocity and key; MIDI
// controllers stand at their defaults (volume 100, pan centre, expression full, others 0).
double modulatorValue(const SfModulator& m, int velocity, int key);

// One playable zone: an instrument zone with its preset zone added.
struct SfZone {
    int keyLo = 0, keyHi = 127, velLo = 0, velHi = 127;
    int sample = -1;           // index into SoundFont::samples
    long startOffset = 0, endOffset = 0, loopStartOffset = 0, loopEndOffset = 0;  // in samples
    int rootKey = -1;          // overridingRootKey (-1 = the sample's)
    int coarseTune = 0;        // semitones
    int fineTune = 0;          // cents
    int scaleTuning = 100;     // cents per key
    int sampleModes = 0;       // 0 no loop, 1 loop, 3 loop until release
    double attenuationCb = 0;  // centibels
    double pan = 0;            // -500 ... 500 (0.1 %)
    double filterFcCents = 13500, filterQCb = 0;
    // Volume envelope, timecents and centibels.
    double delayTc = -12000, attackTc = -12000, holdTc = -12000, decayTc = -12000, sustainCb = 0,
           releaseTc = -12000, keyToHold = 0, keyToDecay = 0;
    // Modulation envelope (timecents; sustain in 0.1 % below full) and how far it moves the
    // filter cut-off (cents at full level).
    double modDelayTc = -12000, modAttackTc = -12000, modHoldTc = -12000, modDecayTc = -12000, modSustain = 0,
           modReleaseTc = -12000, keyToModHold = 0, keyToModDecay = 0, modEnvToFilterFc = 0;
    // Instrument modulators (a zone's own replace its instrument's global ones of the same
    // kind), then the preset's, which add to them.
    std::vector<SfModulator> modulators;
    // Cut-off in cents for this note at time t after the onset (the release is not
    // modelled: by then the note is fading anyway). 13500 or more means no filter.
    struct Filter {
        double baseCents = 13500, envCents = 0;
        double delayS = 0, attackS = 0, holdS = 0, decayS = 0, sustain = 1;
        bool moves() const { return envCents != 0.0; }
        double at(double t) const;
    };
    Filter filterFor(int velocity, int key) const;
};

struct SfPreset {
    std::string name;
    int bank = 0, program = 0;
    std::vector<SfZone> zones;
};

struct SoundFont {
    std::vector<int16_t> data;  // all samples
    std::vector<SfSample> samples;
    std::vector<SfPreset> presets;

    // nullptr when absent.
    const SfPreset* preset(int bank, int program) const;
};

// Throws std::runtime_error on a malformed file.
std::shared_ptr<const SoundFont> loadSoundFont(const std::filesystem::path& file);
std::shared_ptr<const SoundFont> parseSoundFont(const std::vector<uint8_t>& bytes);

// A guitar played from a SoundFont preset. Per note it picks the zones for the key and
// velocity, reads the sample with cubic interpolation at the right rate (looping when
// the zone says so), shapes it with the zone's volume envelope, releases it when the
// note ends and applies the tone settings (brightness, attack, body, dynamics) and the
// organic touches of humanize.h (string detune, pitch glide on the attack, drift).
class SampledGuitar : public GuitarVoice {
public:
    SampledGuitar(std::shared_ptr<const SoundFont> font, const SfPreset* preset, std::string name,
                  int sampleRate = 44100, unsigned seed = 7, ToneSettings tone = {});
    int sampleRate() const override { return sr_; }
    std::string name() const override { return name_; }
    std::vector<float> renderNote(const PerformanceNote& note, int stringCount) const override;

private:
    std::shared_ptr<const SoundFont> font_;
    const SfPreset* preset_;
    std::string name_;
    int sr_;
    unsigned seed_;
    ToneSettings tone_;
    // Per zone of the preset: samples before the string sounds (skipped, see soundfont.cpp).
    std::vector<long> leadIn_;
};

}  // namespace fl
