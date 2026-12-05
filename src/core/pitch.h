#pragma once
// Pitch utilities: MIDI note numbers, frequencies and note names (A4 = 69 = 440 Hz).

#include <optional>
#include <string>
#include <string_view>

namespace fl {

constexpr int kA4Midi = 69;
constexpr double kA4Hz = 440.0;

double midiToHz(double midi, double a4Hz = kA4Hz);
double hzToMidi(double hz, double a4Hz = kA4Hz);

// Scientific pitch name, e.g. 64 -> "E4". Sharps only.
std::string noteName(int midi);
// Pitch class only, e.g. 64 -> "E".
std::string pitchClassName(int midi);
// Parses "E2", "Bb3", "F#4", "C-1". Returns nullopt for invalid input.
std::optional<int> parseNoteName(std::string_view name);

}  // namespace fl
