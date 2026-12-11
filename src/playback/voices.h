#pragma once
// The guitars that can play the tab: sampled ones from SoundFonts when they are installed
// (the GM guitar presets of GeneralUser GS, and the Ichiyanagi classical guitar), then the
// built-in Karplus-Strong models.
//
// Every voice is levelled to the same loudness: `levelDb` is measured with
// voiceLoudnessDb() on a reference phrase (single notes over the neck and two strummed
// chords), so switching guitars does not jump in volume. tests/test_sound.cpp checks
// that the voices stay within 1 dB of each other.

#include <memory>
#include <string>
#include <vector>

#include "playback/performance.h"
#include "playback/soundfont.h"
#include "playback/sound.h"

namespace fl {

// SoundFont files the sampled voices come from (installed by tools/fetch_soundfont*.sh).
inline constexpr const char* kGeneralUserFont = "GeneralUser-GS.sf2";
inline constexpr const char* kIchiyanagiFont = "Classical-Guitar_Ichiyanagi-v1_03.sf2";

struct VoiceEntry {
    std::string name;
    int builtin = -1;  // index into guitarProfiles(), or -1 for a sampled voice
    int bank = 0, program = -1;  // SoundFont preset of a sampled voice
    double levelDb = 0.0;  // output gain that brings the voice to the common loudness
    std::string font = kGeneralUserFont;  // the SoundFont file of a sampled voice (in soundfonts/)
    bool sampled() const { return builtin < 0; }
};

// Sampled voices first (they sound the most natural): GeneralUser GS's when `withSampled`,
// the Ichiyanagi nylon guitars when `withIchiyanagi`.
std::vector<VoiceEntry> voiceCatalog(bool withSampled, bool withIchiyanagi = false);

// nullptr when a sampled voice's preset is not in `font` (or no font is given).
std::unique_ptr<GuitarVoice> makeVoice(const VoiceEntry& entry, const std::shared_ptr<const SoundFont>& font,
                                       int sampleRate, const ToneSettings& tone, unsigned seed = 7);

// The reference phrase the levels are measured on (standard tuning, 6 strings).
std::vector<PerformanceNote> loudnessReferencePhrase();

// Integrated loudness of the voice playing the reference phrase, in dB (K-weighted mean
// square over 400 ms blocks with a relative gate, as in LUFS; the offset is arbitrary).
double voiceLoudnessDb(const GuitarVoice& voice);

}  // namespace fl
