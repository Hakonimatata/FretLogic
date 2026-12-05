#include "core/pitch.h"

#include <array>
#include <cctype>
#include <cmath>
#include <stdexcept>

namespace fl {

namespace {
constexpr std::array<const char*, 12> kSharpNames = {"C",  "C#", "D",  "D#", "E",  "F",
                                                     "F#", "G",  "G#", "A",  "A#", "B"};
}

double midiToHz(double midi, double a4Hz) { return a4Hz * std::pow(2.0, (midi - kA4Midi) / 12.0); }

double hzToMidi(double hz, double a4Hz) {
    if (hz <= 0.0) throw std::invalid_argument("Frequency must be positive");
    return kA4Midi + 12.0 * std::log2(hz / a4Hz);
}

std::string pitchClassName(int midi) { return kSharpNames[static_cast<size_t>(((midi % 12) + 12) % 12)]; }

std::string noteName(int midi) {
    const int octave = static_cast<int>(std::floor(midi / 12.0)) - 1;
    return pitchClassName(midi) + std::to_string(octave);
}

std::optional<int> parseNoteName(std::string_view name) {
    while (!name.empty() && std::isspace(static_cast<unsigned char>(name.front()))) name.remove_prefix(1);
    while (!name.empty() && std::isspace(static_cast<unsigned char>(name.back()))) name.remove_suffix(1);
    if (name.size() < 2) return std::nullopt;
    static constexpr int kBase[] = {9, 11, 0, 2, 4, 5, 7};  // A B C D E F G
    const char letter = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
    if (letter < 'A' || letter > 'G') return std::nullopt;
    int pc = kBase[letter - 'A'];
    size_t i = 1;
    if (name[i] == '#') {
        ++pc;
        ++i;
    } else if (name[i] == 'b') {
        --pc;
        ++i;
    }
    if (i >= name.size()) return std::nullopt;
    bool negative = false;
    if (name[i] == '-') {
        negative = true;
        ++i;
    }
    if (i >= name.size()) return std::nullopt;
    int octave = 0;
    for (; i < name.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(name[i]))) return std::nullopt;
        octave = octave * 10 + (name[i] - '0');
    }
    if (negative) octave = -octave;
    return (octave + 1) * 12 + pc;
}

}  // namespace fl
