#pragma once
// Fretted instrument model: tuning, fret count and capo.
//
// Conventions shared by the whole application:
//  * Strings are numbered as in tablature: string 1 is the highest-pitched
//    string. Tuning::openPitches[0] is string 1.
//  * Fret numbers in a FretPosition are relative to the capo, exactly as they
//    are written in tab with a "Capo N" marking. The physical fret is fret + capo.

#include <compare>
#include <string>
#include <vector>

namespace fl {

struct Tuning {
    std::string name;
    std::vector<int> openPitches;  // MIDI, string 1 (highest) first

    int stringCount() const { return static_cast<int>(openPitches.size()); }
    // Build from note names written low to high, e.g. "E2 A2 D3 G3 B3 E4".
    static Tuning fromNames(const std::string& name, const std::string& lowToHigh);
    // Note names low to high, as guitarists write them.
    std::string describe() const;
    bool operator==(const Tuning&) const = default;
};

const Tuning& standardTuning();
const std::vector<Tuning>& presetTunings();

struct FretPosition {
    int string = 1;  // 1 = highest string
    int fret = 0;    // capo-relative
    auto operator<=>(const FretPosition&) const = default;
};

struct Instrument {
    std::string name = "Guitar";
    Tuning tuning = standardTuning();
    int fretCount = 22;
    int capo = 0;
    double scaleLengthMm = 648.0;

    // Throws std::invalid_argument for impossible configurations.
    void validate() const;

    int stringCount() const { return tuning.stringCount(); }
    int maxRelativeFret() const { return fretCount - capo; }
    int effectiveOpenPitch(int string) const;  // includes capo
    int pitchAt(FretPosition p) const;         // throws for invalid positions
    bool isValid(FretPosition p) const;
    int absoluteFret(FretPosition p) const { return p.fret + capo; }
    int lowestPitch() const;
    int highestPitch() const;
    Instrument withCapo(int newCapo) const;
    std::string describe() const;
    bool operator==(const Instrument&) const = default;
};

}  // namespace fl
