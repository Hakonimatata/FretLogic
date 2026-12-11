#pragma once
// Clean guitar effects for tab playback, applied offline to the rendered guitar (like the
// reverb) in a fixed pedal-board order: vibrato and tremolo on the mono guitar, then stereo
// with the phaser (its two sides swept a quarter cycle apart), the chorus (one swept delay
// line per side) and the delay (mono, ping-pong, stereo offset or tape echoes, darker on each
// repeat as tape or analogue delays are). Settings in EffectSettings (sound.h).
//
// The modulated delay lines are read with cubic interpolation. Offline, the vibrato reads
// both sides of "now", so it adds no latency and the notes stay on the beat.

#include <string>
#include <vector>

#include "playback/sound.h"

namespace fl {

// The note values the delay can follow: "Free" (delayMs) first.
const std::vector<std::string>& delaySyncNames();  // Free, 1/4, 1/8 dotted, 1/8, 1/4 triplet, 1/16
// The delay's stereo modes (EffectSettings::delayMode): Mono, Ping-pong, Stereo offset, Tape.
const std::vector<std::string>& delayModeNames();
// The delay time in seconds for these settings at `bpm` (beats are quarter notes).
double delayTimeS(const EffectSettings& e, double bpm);

// Mono guitar -> interleaved stereo with the effects; longer than the input when the delay or
// the chorus leaves a tail. With no effect on it is monoToStereo(mono).
// `startS` is where `mono` starts in the song, so the LFOs are where a full render has them:
// a window rendered alone matches the same part of the whole (once the delay has filled up).
std::vector<float> applyEffects(const std::vector<float>& mono, int sampleRate, const EffectSettings& e, double bpm,
                                double startS = 0.0);

// The whole chain after the guitar: effects, then the reverb.
std::vector<float> processTabSound(const std::vector<float>& mono, int sampleRate, const SoundSettings& s, double bpm,
                                   double startS = 0.0);

}  // namespace fl
