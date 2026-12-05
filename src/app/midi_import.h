#pragma once
// Standard MIDI File import (formats 0 and 1, per the MIDI 1.0 SMF specification).
//
// readMidi() parses a file into notes on FretLogic's tick grid (kPPQ per quarter) with the
// file's tempo map and time signature. importMidi() puts the chosen tracks into a project
// as user notes: pitches outside the guitar can be folded in by octaves, chords with more
// notes than strings are thinned, and the tab fingers the notes. A file written by
// FretLogic's own MIDI export (one channel per string) keeps its strings and frets.

#include <filesystem>
#include <set>
#include <string>
#include <vector>

#include "core/project.h"

namespace fl {

struct MidiTrack {
    std::string name;      // track name meta event, or "" when the file has none
    std::string instrument;  // instrument name meta event, or ""
    int program = -1;      // first program change (GM 0-127), -1 = none
    int noteCount = 0;
    int lowPitch = 127, highPitch = 0;
    std::set<int> channels;  // 0-15
    bool drums = false;      // all notes on channel 10 (index 9)
};

struct MidiNote {
    int track = 0;
    int channel = 0;
    int pitch = 60;
    double velocity = 0.8;  // 0..1
    Tick start = 0;         // kPPQ ticks from the start of the file
    Tick duration = 0;
};

struct MidiSong {
    std::string title;  // first track name of a format-1 conductor track, or ""
    std::vector<MidiTrack> tracks;
    std::vector<MidiNote> notes;  // sorted by start, then pitch
    // Tempo changes: (tick, microseconds per quarter note). Always starts at tick 0.
    std::vector<std::pair<Tick, double>> tempos;
    TimeSignature timeSignature;
    bool hasTimeSignature = false;

    Tick endTick() const;
    double bpmAtStart() const { return 60e6 / tempos.front().second; }
    // Beat times (seconds) of every quarter note from tick 0 to at least minDurationS and
    // the last note, with the file's tempo changes.
    TempoMap tempoMap(double minDurationS = 0.0) const;
};

// Throws std::runtime_error for files that are not Standard MIDI Files.
MidiSong parseMidi(const std::vector<uint8_t>& bytes);
MidiSong readMidi(const std::filesystem::path& file);

struct MidiImportOptions {
    std::set<int> tracks;     // track indices to import; empty = every track without drums
    bool replace = true;      // remove the project's notes first
    Tick atTick = 0;          // where the file's start goes
    bool useTempo = true;     // take the file's tempo map and time signature (with replace)
    bool foldOctaves = true;  // move pitches the guitar cannot play by octaves into its range
    bool keepStrings = true;  // channel = string, as FretLogic's export writes it
};

struct MidiImportReport {
    std::vector<std::string> ids;  // the new notes
    int skippedRange = 0;   // pitches outside the guitar (not folded)
    int folded = 0;         // moved by octaves into the guitar's range
    int thinned = 0;        // dropped from chords with more notes than strings
    int merged = 0;         // the same pitch twice at once
    bool stringsFromChannels = false;
};

// One undoable edit: the caller wraps it. recordingDurationS is the length of the
// project's audio (0 when it has none), so the tempo map covers it.
MidiImportReport importMidi(Project& p, const MidiSong& song, const MidiImportOptions& options,
                            double recordingDurationS);

}  // namespace fl
