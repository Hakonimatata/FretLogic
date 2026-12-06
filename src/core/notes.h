#pragma once
// Note entities.
//
// DetectedNote is a raw measurement produced by analysis. It is never edited; it
// records what the analysis heard and how sure it was.
//
// TabNote is the musical interpretation shown in the tablature: a pitch played
// at a specific string/fret, positioned on the musical grid. It keeps both the
// measured onset (seconds) and the quantized position (ticks).

#include <string>
#include <vector>

#include "core/instrument.h"
#include "core/timing.h"

namespace fl {

std::string newId();

enum class NoteSource { Detected, Edited, Added };

// How a note is articulated. Legato techniques (hammer-on, pull-off, slide) are
// played on the same string as the previous note and are not plucked again.
enum class Technique { None, HammerOn, PullOff, Slide, Bend, Harmonic };
const char* toString(Technique t);
Technique techniqueFromString(const std::string& s);
inline bool isLegato(Technique t) {
    return t == Technique::HammerOn || t == Technique::PullOff || t == Technique::Slide;
}
const char* toString(NoteSource s);
NoteSource noteSourceFromString(const std::string& s);

struct DetectedNote {
    std::string id;
    double onsetS = 0.0;
    double offsetS = 0.0;
    int pitch = 60;            // MIDI
    double confidence = 0.0;   // 0..1, heuristic from model activations
    double amplitude = 0.0;    // mean note activation 0..1
    double onsetStrength = 0.0;
    std::vector<int> alternativePitches;  // e.g. octave ambiguity
    double pluck = 0.0;        // spectral-flux attack strength at the onset (unit: envelope std)
    double velocity = 0.0;     // played dynamics 0..1 measured in the audio (0 = not measured)
    Technique technique = Technique::None;  // detected articulation
    int fromPitch = 0;         // legato: pitch of the note it continues from
    // Basic Pitch evidence at the onset (-1 = not measured): peak onset activation within
    // two frames, mean note activation over the first 100 ms. Inputs of the combined
    // confidence (analysis/confidence_model.h).
    double bpOnset = -1.0, bpFrame = -1.0;
    double durationS() const { return offsetS - onsetS; }
    bool operator==(const DetectedNote&) const = default;
};

struct TabNote {
    std::string id;
    int pitch = 60;  // sounding MIDI pitch; agrees with position on the instrument
    FretPosition position;
    Tick startTick = 0;  // quantized musical position
    Tick durationTicks = kPPQ;
    double onsetS = 0.0;     // measured (or user-set) performance time
    double durationS = 0.5;  // measured duration
    double velocity = 0.8;   // 0..1
    double confidence = 1.0; // copied from detection; 1 for user-added notes
    NoteSource source = NoteSource::Detected;
    std::string detectedId;  // link to the DetectedNote it came from
    bool locked = false;     // string/fret fixed by the user; optimizer must keep it
    Technique technique = Technique::None;
    int bendSemitones = 0;   // Technique::Bend: 1 = half, 2 = full
    bool letRing = false;
    bool muted = false;      // shown grey; not played and not exported (Shift+right-click, M)
    // The audio lane the analysis found it in (tinted with the lane's colour); -1 = the whole
    // mix, or a note that was drawn, typed or imported.
    int sourceLane = -1;

    Tick endTick() const { return startTick + durationTicks; }
    bool operator==(const TabNote&) const = default;
};

}  // namespace fl
