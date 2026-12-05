#include "core/project.h"

#include <stdexcept>

namespace fl {

const char* toString(Subdivision s) {
    switch (s) {
        case Subdivision::Quarter: return "1/4";
        case Subdivision::Eighth: return "1/8";
        case Subdivision::Sixteenth: return "1/16";
        case Subdivision::ThirtySecond: return "1/32";
        case Subdivision::EighthTriplet: return "1/8T";
        case Subdivision::SixteenthTriplet: return "1/16T";
    }
    return "1/16";
}

Subdivision subdivisionFromString(const std::string& s) {
    for (auto v : {Subdivision::Quarter, Subdivision::Eighth, Subdivision::Sixteenth, Subdivision::ThirtySecond,
                   Subdivision::EighthTriplet, Subdivision::SixteenthTriplet})
        if (s == toString(v)) return v;
    throw std::invalid_argument("Unknown grid subdivision: " + s);
}

const char* toString(FingeringPreset p) {
    switch (p) {
        case FingeringPreset::Easiest: return "easiest";
        case FingeringPreset::MinimumMovement: return "minimum-movement";
        case FingeringPreset::Beginner: return "beginner";
        case FingeringPreset::Advanced: return "advanced";
        case FingeringPreset::NearPosition: return "near-position";
    }
    return "easiest";
}

FingeringPreset fingeringPresetFromString(const std::string& s) {
    for (auto v : {FingeringPreset::Easiest, FingeringPreset::MinimumMovement, FingeringPreset::Beginner,
                   FingeringPreset::Advanced, FingeringPreset::NearPosition})
        if (s == toString(v)) return v;
    throw std::invalid_argument("Unknown fingering preset: " + s);
}

}  // namespace fl
