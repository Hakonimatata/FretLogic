#pragma once
// Performance events: the well-defined input to the playback engine.
//
// The playback engine never sees the editor or GUI. It receives PerformanceNotes
// that say exactly which string and fret is played, when, for how long and how
// hard. Any synthesis back-end (physical model, samples) implements GuitarVoice.

#include <memory>
#include <string>
#include <vector>

#include "core/instrument.h"
#include "core/notes.h"
#include "core/timing.h"

namespace fl {

enum class Articulation { Normal, Muted, PalmMuted };

struct PerformanceNote {
    int string = 1;  // 1 = highest
    int fret = 0;    // capo-relative
    int pitch = 60;  // sounding MIDI pitch (tuning + capo + fret)
    double startS = 0.0;
    double durationS = 0.5;
    double velocity = 0.8;
    Articulation articulation = Articulation::Normal;
    double detuneCents = 0.0;  // tuning offset of this pluck (humanize.h)
    std::string sourceId;
    bool operator==(const PerformanceNote&) const = default;
};

class GuitarVoice {
public:
    virtual ~GuitarVoice() = default;
    virtual int sampleRate() const = 0;
    virtual std::string name() const = 0;
    // Mono audio starting at the note onset (may extend past the duration: release).
    virtual std::vector<float> renderNote(const PerformanceNote& note, int stringCount) const = 0;
};

enum class TimingMode { Quantized, Performed };

// Pitches are recomputed from the instrument so playback is exactly what the tab says.
std::vector<PerformanceNote> tabToPerformance(const std::vector<TabNote>& notes, const Instrument& inst,
                                              const TempoMap& tempo, TimingMode mode = TimingMode::Quantized);

// A string sounds one note at a time: a new note on a string ends the previous one.
std::vector<PerformanceNote> applyStringChoking(std::vector<PerformanceNote> notes);

// Mono buffer at voice.sampleRate(). totalDurationS extends the buffer if larger. The buffer starts
// at `originS` in the song (the notes keep their own times, so each pluck sounds as in a full render).
std::vector<float> renderPerformance(const std::vector<PerformanceNote>& notes, const GuitarVoice& voice,
                                     int stringCount, double totalDurationS = 0.0, double originS = 0.0);

}  // namespace fl
