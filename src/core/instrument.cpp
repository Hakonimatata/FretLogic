#include "core/instrument.h"

#include <algorithm>
#include <sstream>
#include <stdexcept>

#include "core/pitch.h"

namespace fl {

Tuning Tuning::fromNames(const std::string& name, const std::string& lowToHigh) {
    std::istringstream in(lowToHigh);
    std::vector<int> pitches;
    std::string token;
    while (in >> token) {
        auto p = parseNoteName(token);
        if (!p) throw std::invalid_argument("Invalid note name in tuning: " + token);
        pitches.push_back(*p);
    }
    if (pitches.empty()) throw std::invalid_argument("A tuning needs at least one string");
    std::reverse(pitches.begin(), pitches.end());
    return Tuning{name, pitches};
}

std::string Tuning::describe() const {
    std::string out;
    for (auto it = openPitches.rbegin(); it != openPitches.rend(); ++it) {
        if (!out.empty()) out += ' ';
        out += noteName(*it);
    }
    return out;
}

const Tuning& standardTuning() {
    static const Tuning t = Tuning::fromNames("Standard", "E2 A2 D3 G3 B3 E4");
    return t;
}

const std::vector<Tuning>& presetTunings() {
    static const std::vector<Tuning> presets = {
        standardTuning(),
        Tuning::fromNames("Drop D", "D2 A2 D3 G3 B3 E4"),
        Tuning::fromNames("Half step down", "D#2 G#2 C#3 F#3 A#3 D#4"),
        Tuning::fromNames("Full step down", "D2 G2 C3 F3 A3 D4"),
        Tuning::fromNames("DADGAD", "D2 A2 D3 G3 A3 D4"),
        Tuning::fromNames("Open G", "D2 G2 D3 G3 B3 D4"),
        Tuning::fromNames("Open D", "D2 A2 D3 F#3 A3 D4"),
        Tuning::fromNames("7-string standard", "B1 E2 A2 D3 G3 B3 E4"),
        Tuning::fromNames("Bass standard", "E1 A1 D2 G2"),
    };
    return presets;
}

void Instrument::validate() const {
    if (tuning.openPitches.empty()) throw std::invalid_argument("Instrument has no strings");
    if (fretCount < 1) throw std::invalid_argument("Fret count must be at least 1");
    if (capo < 0 || capo >= fretCount) throw std::invalid_argument("Capo outside the neck");
}

int Instrument::effectiveOpenPitch(int string) const {
    if (string < 1 || string > stringCount()) throw std::invalid_argument("String out of range");
    return tuning.openPitches[static_cast<size_t>(string - 1)] + capo;
}

bool Instrument::isValid(FretPosition p) const {
    return p.string >= 1 && p.string <= stringCount() && p.fret >= 0 && p.fret <= maxRelativeFret();
}

int Instrument::pitchAt(FretPosition p) const {
    if (!isValid(p)) throw std::invalid_argument("Invalid fret position");
    return effectiveOpenPitch(p.string) + p.fret;
}

int Instrument::lowestPitch() const {
    return *std::min_element(tuning.openPitches.begin(), tuning.openPitches.end()) + capo;
}

int Instrument::highestPitch() const {
    return *std::max_element(tuning.openPitches.begin(), tuning.openPitches.end()) + capo +
           maxRelativeFret();
}

Instrument Instrument::withCapo(int newCapo) const {
    Instrument i = *this;
    i.capo = newCapo;
    i.validate();
    return i;
}

std::string Instrument::describe() const {
    std::string s = name + " (" + tuning.name + ": " + tuning.describe();
    if (capo) s += ", capo " + std::to_string(capo);
    return s + ")";
}

}  // namespace fl
