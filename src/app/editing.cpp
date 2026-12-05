#include "app/editing.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <unordered_map>
#include <unordered_set>

#include "analysis/confidence_model.h"
#include "guitar/fingering.h"
#include "guitar/fretboard.h"
#include "tab/beat_track.h"
#include "tab/meter.h"
#include "tab/quantize.h"
#include "tab/repetition.h"

namespace fl {

namespace {

std::string isoNow() {
    const std::time_t t = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    gmtime_s(&tm, &t);
#else
    gmtime_r(&t, &tm);
#endif
    char buf[32];
    std::strftime(buf, sizeof buf, "%Y-%m-%dT%H:%M:%SZ", &tm);
    return buf;
}

Tick grid(const Project& p) { return gridTicks(p.settings.grid); }

void syncSeconds(const Project& p, TabNote& n) {
    // After a musical edit, keep the measured-time fields consistent with the grid.
    n.onsetS = p.tempoMap.ticksToSeconds(static_cast<double>(n.startTick));
    n.durationS = std::max(0.01, p.tempoMap.ticksToSeconds(static_cast<double>(n.endTick())) - n.onsetS);
}

void markEdited(TabNote& n) {
    if (n.source == NoteSource::Detected) n.source = NoteSource::Edited;
}

// Is another note on `string` sounding during [start, end)?
bool stringBusy(const Project& p, const std::string& exceptId, int string, Tick start, Tick end) {
    for (const TabNote& o : p.notes)
        if (o.id != exceptId && o.position.string == string && o.startTick < end && o.endTick() > start &&
            o.startTick == start)
            return true;
    return false;
}

TabNote& require(Project& p, const std::string& id) {
    TabNote* n = findNote(p, id);
    if (!n) throw EditError("Note not found");
    return *n;
}

FingeringWeights currentWeights(const Project& p) {
    return weightsFor(p.settings.fingering, p.settings.targetPosition);
}

void optimizeAll(Project& p);

// Optimise positions of unlocked notes; keep locked ones. Only the visible notes are
// fingered: a hidden note (below the confidence filter, often a false octave or
// overtone) must not pull the hand somewhere the visible notes then have to follow.
// Hidden notes get positions afterwards, fitted around the visible ones.
void optimize(Project& p) {
    sortNotes(p.notes);
    if (p.notes.empty()) return;
    std::vector<size_t> shown;
    for (size_t i = 0; i < p.notes.size(); ++i)
        if (isVisible(p, p.notes[i])) shown.push_back(i);
    if (shown.size() == p.notes.size() || shown.empty()) {
        optimizeAll(p);
        return;
    }
    Project visible = p;
    visible.notes.clear();
    for (size_t i : shown) visible.notes.push_back(p.notes[i]);
    optimizeAll(visible);
    // Hidden notes: re-finger everything with the visible notes held where they are.
    std::vector<TabNote> all = p.notes;
    for (size_t k = 0; k < shown.size(); ++k) {
        all[shown[k]].position = visible.notes[k].position;
        all[shown[k]].locked = true;
    }
    const FingeringResult r = optimizeFingering(all, p.instrument, currentWeights(p));
    for (size_t k = 0; k < shown.size(); ++k) {
        p.notes[shown[k]].position = visible.notes[k].position;
        p.notes[shown[k]].confidence = visible.notes[k].confidence;
    }
    if (r.feasible)
        for (size_t i = 0; i < p.notes.size(); ++i)
            if (!all[i].locked) p.notes[i].position = r.positions[i];
}

void optimizeAll(Project& p) {
    FingeringResult r = optimizeFingering(p.notes, p.instrument, currentWeights(p));
    if (!r.feasible) {
        // Fall back to a per-note choice so the tab is never left inconsistent.
        for (TabNote& n : p.notes) {
            if (n.locked && p.instrument.isValid(n.position) && p.instrument.pitchAt(n.position) == n.pitch) continue;
            auto c = candidatePositions(n.pitch, p.instrument);
            if (!c.empty()) n.position = c.back().fret <= c.front().fret ? c.back() : c.front();
        }
        return;
    }
    for (size_t i = 0; i < p.notes.size(); ++i) {
        p.notes[i].position = r.positions[i];
        // Dropped from a chord that is unplayable with it: most likely a false extra note.
        // Mark it doubtful (it is hidden by any confidence filter above 0.1).
        if (r.dropped[i] && p.notes[i].source == NoteSource::Detected)
            p.notes[i].confidence = std::min(p.notes[i].confidence, 0.1);
    }
}

}  // namespace

TabNote* findNote(Project& p, const std::string& id) {
    for (auto& n : p.notes)
        if (n.id == id) return &n;
    return nullptr;
}

const TabNote* findNote(const Project& p, const std::string& id) {
    for (const auto& n : p.notes)
        if (n.id == id) return &n;
    return nullptr;
}

size_t noteIndex(const Project& p, const std::string& id) {
    for (size_t i = 0; i < p.notes.size(); ++i)
        if (p.notes[i].id == id) return i;
    return static_cast<size_t>(-1);
}

bool isVisible(const Project& p, const TabNote& n) {
    return n.source != NoteSource::Detected || n.confidence + 1e-9 >= p.settings.minConfidence;
}

std::vector<TabNote> visibleNotes(const Project& p) {
    std::vector<TabNote> out;
    out.reserve(p.notes.size());
    for (const TabNote& n : p.notes)
        if (isVisible(p, n)) out.push_back(n);
    return out;
}

void setMinConfidence(Project& p, double minConfidence) {
    const double v = std::clamp(minConfidence, 0.0, 1.0);
    if (v == p.settings.minConfidence) return;
    p.settings.minConfidence = v;
    optimize(p);  // the visible notes are fingered on their own
}

int deleteHiddenNotes(Project& p) {
    const size_t before = p.notes.size();
    std::erase_if(p.notes, [&](const TabNote& n) { return !isVisible(p, n); });
    p.settings.minConfidence = 0.0;
    if (p.notes.size() != before) optimize(p);
    return static_cast<int>(before - p.notes.size());
}

namespace {
// Previous note on the same string that ends near (or overlaps) the start of n.
const TabNote* previousOnString(const Project& p, const TabNote& n) {
    const TabNote* best = nullptr;
    for (const TabNote& o : p.notes) {
        if (&o == &n || o.position.string != n.position.string || o.startTick >= n.startTick) continue;
        if (!best || o.startTick > best->startTick) best = &o;
    }
    return best;
}
}  // namespace

void setTechnique(Project& p, const IdSet& ids, Technique t) {
    for (const auto& id : ids) {
        TabNote* n = findNote(p, id);
        if (!n) continue;
        Technique applied = t;
        if (t == Technique::HammerOn || t == Technique::PullOff) {
            const TabNote* prev = previousOnString(p, *n);
            if (!prev) throw EditError("Hammer-on/pull-off needs an earlier note on the same string");
            if (prev->pitch == n->pitch) throw EditError("Hammer-on/pull-off needs a different fret than the previous note");
            applied = n->pitch > prev->pitch ? Technique::HammerOn : Technique::PullOff;
        } else if (t == Technique::Slide) {
            const TabNote* prev = previousOnString(p, *n);
            if (!prev || prev->pitch == n->pitch) throw EditError("A slide needs an earlier note on the same string at another fret");
        }
        n->technique = n->technique == applied && t != Technique::None ? Technique::None : applied;
        if (n->technique == Technique::Bend && n->bendSemitones == 0) n->bendSemitones = 2;
        if (n->technique != Technique::Bend) n->bendSemitones = 0;
        if (n->source == NoteSource::Detected) n->source = NoteSource::Edited;
    }
}

void toggleLetRing(Project& p, const IdSet& ids) {
    bool any = false;
    for (const auto& id : ids)
        if (const TabNote* n = findNote(p, id); n && !n->letRing) any = true;
    for (const auto& id : ids)
        if (TabNote* n = findNote(p, id)) {
            n->letRing = any;
            if (n->source == NoteSource::Detected) n->source = NoteSource::Edited;
        }
}

void applyAnalysis(Project& p, const AnalysisResult& result, double recordingDurationS) {
    const bool whole = result.analysedStartS <= 0.01 && result.analysedEndS >= recordingDurationS - 0.01;
    const double t0 = result.analysedStartS, t1 = result.analysedEndS;
    if (whole || !p.analysis.analyzed) {
        const double firstNote = result.notes.empty() ? 0.0 : result.notes.front().onsetS;
        TempoChoice choice = chooseTempo(result.tempo, result.tempoFromNotes, firstNote);
        choice.timeSignature = p.tempoMap.timeSignature();
        choice.variable = true;  // follow the performance; "Make tempo constant" straightens it
        std::vector<double> beats = result.tempo.beatTimes;
        if (p.settings.analysis.estimateTempo && !std::getenv("FL_BT_OFF")) {
            // Follow the performer: beats from the notes, with a tempo that may drift.
            const double period = 60.0 / (choice.bpm > 0 ? choice.bpm : 120.0);
            const PulseTrack pt = trackPulses(result.notes, period, recordingDurationS);
            if (pt.pulses.size() >= 4) {
                beats = pt.pulses;
                choice.bpm = 60.0 / pt.period;
                choice.downbeatS = beats.front();
                for (double b : beats)
                    if (b <= firstNote + 0.05) choice.downbeatS = b;
            }
        }
        const std::vector<double> pulses = beats;
        if (p.settings.analysis.estimateTempo) {
            // Time signature, tempo octave and bar 1 from where the bass falls.
            const MeterEstimate m = estimateMeter(beats, result.notes, p.instrument.lowestPitch());
            if (m.confident && m.beats.size() >= 4) {
                choice.timeSignature = m.timeSignature;
                choice.bpm /= m.pulsesPerBeat;
                choice.downbeatS = m.downbeatS;
                beats = m.beats;
            }
        }
        p.analysis.trackedBeats = pulses;  // the raw pulse; tempo octave is in the map
        p.tempoMap = buildTempoMap(choice, beats, recordingDurationS);
        p.tempoFromAnalysis = true;
        p.analysis.estimatedBpm = choice.bpm;
        p.analysis.tempoConfidence = result.tempo.confidence;
    }
    // Replace detected notes in the analysed range; keep user work.
    std::erase_if(p.detectedNotes, [&](const DetectedNote& d) { return d.onsetS >= t0 && d.onsetS < t1; });
    p.detectedNotes.insert(p.detectedNotes.end(), result.notes.begin(), result.notes.end());
    std::sort(p.detectedNotes.begin(), p.detectedNotes.end(),
              [](const auto& a, const auto& b) { return a.onsetS < b.onsetS; });
    std::erase_if(p.notes, [&](const TabNote& n) {
        return n.source == NoteSource::Detected && n.onsetS >= t0 && n.onsetS < t1;
    });
    std::vector<TabNote> fresh =
        tabNotesFromDetected(result.notes, p.tempoMap, grid(p), p.instrument, p.settings.analysis.mode);
    // Do not add detections that collide with kept user notes.
    for (TabNote& n : fresh) {
        const bool collides = std::any_of(p.notes.begin(), p.notes.end(), [&](const TabNote& o) {
            return o.startTick == n.startTick && (o.pitch == n.pitch || p.settings.analysis.mode == AnalysisMode::Monophonic);
        });
        if (!collides) p.notes.push_back(n);
    }
    sortNotes(p.notes);
    // Lower the confidence of new notes that the repetitions of their bar lack.
    std::unordered_set<std::string> freshIds;
    for (const TabNote& n : fresh) freshIds.insert(n.id);
    applyRepetitionConfidence(p.notes, p.tempoMap, {}, &freshIds);
    // One calibrated number from the model confidence, Basic Pitch evidence and repetitions.
    {
        const auto support = repetitionSupport(p.notes, p.tempoMap);
        std::unordered_map<std::string, const DetectedNote*> byId;
        for (const DetectedNote& d : result.notes) byId[d.id] = &d;
        for (size_t i = 0; i < p.notes.size(); ++i) {
            TabNote& n = p.notes[i];
            if (!freshIds.contains(n.id)) continue;
            const auto it = byId.find(n.detectedId);
            if (it == byId.end()) continue;
            n.confidence = combinedConfidence(p.settings.analysis.noteModel, n.confidence, it->second->bpOnset,
                                              it->second->bpFrame, support[i].repeats > 0 ? support[i].support : -1.0);
        }
    }
    optimize(p);
    p.analysis.analyzed = true;
    p.analysis.model = result.model.empty() ? BasicPitchModel::description() : result.model;
    p.analysis.analyzedAt = isoNow();
    if (!whole) p.analysis.range = std::make_pair(t0, t1);
    else p.analysis.range.reset();
}

void requantizeProject(Project& p) {
    requantize(p.notes, p.tempoMap, grid(p), p.settings.analysis.mode);
}

void setTempo(Project& p, double bpm, double recordingDurationS) {
    if (bpm < 20 || bpm > 400) throw EditError("Tempo must be between 20 and 400 BPM");
    const double downbeat = p.tempoMap.firstBeat();
    p.tempoMap = TempoMap::constant(bpm, recordingDurationS, downbeat, p.tempoMap.timeSignature());
    p.tempoFromAnalysis = false;
    requantizeProject(p);
}

void makeTempoConstant(Project& p, double recordingDurationS) {
    const auto& beats = p.tempoMap.beatTimes();
    double bpm = p.tempoMap.averageBpm();
    if (beats.size() >= 4) {
        // Only the beats inside the recording matter (the map is extended past the end).
        std::vector<double> inside;
        for (double b : beats)
            if (b <= recordingDurationS) inside.push_back(b);
        if (inside.size() >= 4) bpm = 60.0 / fitConstantBeats(inside).first;
    }
    p.tempoMap = TempoMap::constant(bpm, recordingDurationS, p.tempoMap.firstBeat(), p.tempoMap.timeSignature());
    requantizeProject(p);
}

void followPerformanceTempo(Project& p, double recordingDurationS) {
    if (p.analysis.trackedBeats.size() < 4)
        throw EditError("No tracked beats: analyse the recording first");
    TempoChoice c;
    c.bpm = p.tempoMap.averageBpm();
    c.variable = true;
    c.downbeatS = p.tempoMap.firstBeat();
    c.timeSignature = p.tempoMap.timeSignature();
    // Keep the user's tempo octave: thin out or subdivide the tracked beats to match it.
    std::vector<double> beats = p.analysis.trackedBeats;
    const double trackedBpm = 60.0 / std::max(1e-3, fitConstantBeats(beats).first);
    if (c.bpm > trackedBpm * 1.5) beats = subdivideBeats(beats, 2);
    else if (c.bpm < trackedBpm / 1.5) beats = thinBeats(beats, 2, c.downbeatS);
    p.tempoMap = buildTempoMap(c, beats, recordingDurationS);
    requantizeProject(p);
}

void scaleTempo(Project& p, int factorNum, int factorDen, double recordingDurationS) {
    if (p.tempoMap.isConstant()) {
        setTempo(p, p.tempoMap.averageBpm() * factorNum / factorDen, recordingDurationS);
        return;
    }
    std::vector<double> beats = p.tempoMap.beatTimes();
    if (factorNum > factorDen) beats = subdivideBeats(beats, factorNum / factorDen);
    else beats = thinBeats(beats, factorDen / factorNum, p.tempoMap.firstBeat());
    if (beats.size() < 2) throw EditError("Tempo change not possible");
    p.tempoMap = TempoMap(std::move(beats), p.tempoMap.timeSignature());
    requantizeProject(p);
}

void setDownbeat(Project& p, double seconds, double recordingDurationS) {
    if (!p.tempoMap.isConstant() && p.analysis.trackedBeats.size() >= 4) {
        TempoChoice c;
        c.bpm = p.tempoMap.averageBpm();
        c.variable = true;
        c.downbeatS = std::max(0.0, seconds);
        c.timeSignature = p.tempoMap.timeSignature();
        // Beats of the current map after the new downbeat keep the performed timing.
        p.tempoMap = buildTempoMap(c, p.tempoMap.beatTimes(), recordingDurationS);
        requantizeProject(p);
        return;
    }
    const double bpm = p.tempoMap.averageBpm();
    p.tempoMap = TempoMap::constant(bpm, recordingDurationS, std::max(0.0, seconds), p.tempoMap.timeSignature());
    p.tempoFromAnalysis = false;
    requantizeProject(p);
}

void setTimeSignature(Project& p, TimeSignature ts) {
    ts.validate();
    p.tempoMap.setTimeSignature(ts);
}

void setGrid(Project& p, Subdivision g) {
    p.settings.grid = g;
    requantizeProject(p);
}

void reoptimizeFingering(Project& p) { optimize(p); }

void setFingeringPreset(Project& p, FingeringPreset preset, int targetPosition) {
    p.settings.fingering = preset;
    p.settings.targetPosition = targetPosition;
    optimize(p);
}

namespace {
void refitAfterInstrumentChange(Project& p) {
    std::erase_if(p.notes, [&](const TabNote& n) { return candidatePositions(n.pitch, p.instrument).empty(); });
    for (TabNote& n : p.notes) {
        if (!p.instrument.isValid(n.position) || p.instrument.pitchAt(n.position) != n.pitch) {
            n.locked = false;
            n.position = candidatePositions(n.pitch, p.instrument).front();
        }
    }
    optimize(p);
}
}  // namespace

void setCapo(Project& p, int capo) {
    Instrument i = p.instrument;
    i.capo = capo;
    i.validate();
    p.instrument = i;
    refitAfterInstrumentChange(p);
}

void setTuning(Project& p, const Tuning& tuning) {
    Instrument i = p.instrument;
    i.tuning = tuning;
    i.validate();
    p.instrument = i;
    refitAfterInstrumentChange(p);
}

void setFretCount(Project& p, int frets) {
    Instrument i = p.instrument;
    i.fretCount = frets;
    i.capo = std::min(i.capo, frets - 1);
    i.validate();
    p.instrument = i;
    refitAfterInstrumentChange(p);
}

void setPosition(Project& p, const std::string& id, FretPosition pos) {
    TabNote& n = require(p, id);
    if (!p.instrument.isValid(pos)) throw EditError("That position is outside the neck");
    if (stringBusy(p, id, pos.string, n.startTick, n.endTick()))
        throw EditError("String " + std::to_string(pos.string) + " is already used by another note in this chord");
    n.position = pos;
    n.pitch = p.instrument.pitchAt(pos);
    n.locked = true;
    markEdited(n);
}

void setFret(Project& p, const std::string& id, int fret) {
    TabNote& n = require(p, id);
    setPosition(p, id, {n.position.string, fret});
}

void moveToAdjacentString(Project& p, const std::string& id, int direction) {
    TabNote& n = require(p, id);
    for (int s = n.position.string + direction; s >= 1 && s <= p.instrument.stringCount(); s += direction) {
        const int fret = n.pitch - p.instrument.effectiveOpenPitch(s);
        if (fret < 0 || fret > p.instrument.maxRelativeFret()) continue;
        if (stringBusy(p, id, s, n.startTick, n.endTick())) continue;
        n.position = {s, fret};
        n.locked = true;
        markEdited(n);
        return;
    }
    throw EditError("No other string can play this pitch");
}

void transpose(Project& p, const IdSet& ids, int semitones) {
    for (const auto& id : ids) {
        TabNote& n = require(p, id);
        const int pitch = n.pitch + semitones;
        const FretPosition same{n.position.string, n.position.fret + semitones};
        if (p.instrument.isValid(same)) {
            n.position = same;
        } else {
            auto c = candidatePositions(pitch, p.instrument);
            if (c.empty()) throw EditError("Pitch outside the instrument's range");
            n.position = c.front();
        }
        n.pitch = pitch;
        markEdited(n);
    }
}

void setDurationTicks(Project& p, const IdSet& ids, Tick ticks) {
    if (ticks <= 0) throw EditError("Duration must be positive");
    for (const auto& id : ids) {
        TabNote& n = require(p, id);
        n.durationTicks = ticks;
        syncSeconds(p, n);
        markEdited(n);
    }
}

void scaleDuration(Project& p, const IdSet& ids, double factor) {
    const Tick g = std::max<Tick>(grid(p) / 2, kPPQ / 16);
    for (const auto& id : ids) {
        TabNote& n = require(p, id);
        n.durationTicks = std::max(g, static_cast<Tick>(std::llround(static_cast<double>(n.durationTicks) * factor)));
        syncSeconds(p, n);
        markEdited(n);
    }
}

void moveNotes(Project& p, const IdSet& ids, Tick delta) {
    for (const auto& id : ids) {
        TabNote& n = require(p, id);
        n.startTick = std::max<Tick>(0, n.startTick + delta);
        syncSeconds(p, n);
        markEdited(n);
    }
    sortNotes(p.notes);
}

void deleteNotes(Project& p, const IdSet& ids) {
    std::erase_if(p.notes, [&](const TabNote& n) { return ids.count(n.id) > 0; });
}

std::string addNote(Project& p, Tick start, int string, int fret, Tick durationTicks) {
    const FretPosition pos{string, fret};
    if (!p.instrument.isValid(pos)) throw EditError("That position is outside the neck");
    if (stringBusy(p, "", string, start, start + durationTicks)) throw EditError("That string already has a note here");
    TabNote n;
    n.id = newId();
    n.position = pos;
    n.pitch = p.instrument.pitchAt(pos);
    n.startTick = std::max<Tick>(0, start);
    n.durationTicks = std::max<Tick>(durationTicks, 1);
    n.source = NoteSource::Added;
    n.locked = true;
    n.confidence = 1.0;
    syncSeconds(p, n);
    p.notes.push_back(n);
    sortNotes(p.notes);
    return n.id;
}

std::string addPitchNote(Project& p, Tick start, int pitch, Tick durationTicks) {
    const auto pos = candidatePositions(pitch, p.instrument);
    if (pos.empty()) throw EditError("The instrument cannot play that pitch");
    TabNote n;
    n.id = newId();
    n.pitch = pitch;
    n.position = pos.front();  // until the fingering below
    n.startTick = std::max<Tick>(0, start);
    n.durationTicks = std::max<Tick>(durationTicks, 1);
    n.source = NoteSource::Added;
    n.locked = false;  // the fingering decides where it is played
    n.confidence = 1.0;
    syncSeconds(p, n);
    p.notes.push_back(n);
    optimize(p);
    return n.id;
}

void movePitchNotes(Project& p, const IdSet& ids, Tick deltaTicks, int deltaPitch) {
    for (const auto& id : ids) {
        const TabNote& n = require(p, id);
        if (candidatePositions(n.pitch + deltaPitch, p.instrument).empty())
            throw EditError("Pitch outside the instrument's range");
    }
    for (const auto& id : ids) {
        TabNote& n = require(p, id);
        n.startTick = std::max<Tick>(0, n.startTick + deltaTicks);
        if (deltaPitch != 0) {
            n.pitch += deltaPitch;
            n.position = candidatePositions(n.pitch, p.instrument).front();
            n.technique = Technique::None;  // a hammer-on etc. belonged to the old pitch
        }
        n.locked = false;
        syncSeconds(p, n);
        markEdited(n);
    }
    optimize(p);
}

void setNoteSpan(Project& p, const std::string& id, Tick start, Tick durationTicks) {
    if (durationTicks <= 0) throw EditError("Duration must be positive");
    TabNote& n = require(p, id);
    n.startTick = std::max<Tick>(0, start);
    n.durationTicks = durationTicks;
    syncSeconds(p, n);
    markEdited(n);
    if (!n.locked) optimize(p);  // a longer note may now overlap one on its string
    else sortNotes(p.notes);
}

std::vector<std::string> duplicateNotes(Project& p, const IdSet& ids, Tick deltaTicks, int deltaPitch) {
    std::vector<TabNote> copies;
    for (const TabNote& n : p.notes)
        if (ids.count(n.id)) copies.push_back(n);
    if (copies.empty()) return {};
    if (deltaPitch != 0)
        for (const TabNote& n : copies)
            if (candidatePositions(n.pitch + deltaPitch, p.instrument).empty())
                throw EditError("Pitch outside the instrument's range");
    std::vector<std::string> out;
    for (TabNote n : copies) {
        n.id = newId();
        n.startTick = std::max<Tick>(0, n.startTick + deltaTicks);
        if (deltaPitch != 0) {
            n.pitch += deltaPitch;
            n.position = candidatePositions(n.pitch, p.instrument).front();
            n.technique = Technique::None;
            n.locked = false;
        }
        n.source = NoteSource::Added;
        syncSeconds(p, n);
        out.push_back(n.id);
        p.notes.push_back(n);
    }
    if (deltaPitch != 0) optimize(p);
    else sortNotes(p.notes);
    return out;
}

Tick duplicateOffset(const Project& p, const IdSet& ids) {
    Tick lo = 0, hi = 0;
    bool any = false;
    for (const TabNote& n : p.notes) {
        if (!ids.count(n.id)) continue;
        lo = any ? std::min(lo, n.startTick) : n.startTick;
        hi = any ? std::max(hi, n.endTick()) : n.endTick();
        any = true;
    }
    if (!any) return 0;
    const TimeSignature ts = p.tempoMap.timeSignature();
    const Tick beat = ts.ticksPerBeat(), bar = ts.ticksPerBar();
    const Tick span = hi - (lo / beat) * beat;
    const Tick unit = span >= bar ? bar : beat;
    return std::max<Tick>(unit, (span + unit - 1) / unit * unit);
}

double tapTempoBpm(const std::vector<double>& tapTimesS) {
    if (tapTimesS.size() < 3) return 0.0;
    std::vector<double> d;
    for (size_t i = 1; i < tapTimesS.size(); ++i) d.push_back(tapTimesS[i] - tapTimesS[i - 1]);
    std::nth_element(d.begin(), d.begin() + d.size() / 2, d.end());
    double med = d[d.size() / 2];
    if (d.size() % 2 == 0) {
        const double lower = *std::max_element(d.begin(), d.begin() + d.size() / 2);
        med = 0.5 * (med + lower);
    }
    return med > 0 ? 60.0 / med : 0.0;
}

std::string splitNote(Project& p, const std::string& id) {
    TabNote& n = require(p, id);
    const Tick g = grid(p);
    Tick half = (n.durationTicks / 2 / g) * g;
    if (half <= 0) half = n.durationTicks / 2;
    if (half <= 0) throw EditError("Note is too short to split");
    TabNote second = n;
    second.id = newId();
    second.startTick = n.startTick + half;
    second.durationTicks = n.durationTicks - half;
    n.durationTicks = half;
    syncSeconds(p, n);
    syncSeconds(p, second);
    markEdited(n);
    markEdited(second);
    p.notes.push_back(second);
    sortNotes(p.notes);
    return second.id;
}

void mergeNotes(Project& p, const IdSet& ids) {
    std::vector<TabNote*> sel;
    for (const auto& id : ids) sel.push_back(&require(p, id));
    if (sel.size() < 2) throw EditError("Select at least two notes to merge");
    std::sort(sel.begin(), sel.end(), [](auto* a, auto* b) { return a->startTick < b->startTick; });
    for (auto* n : sel)
        if (n->pitch != sel.front()->pitch) throw EditError("Only notes with the same pitch can be merged");
    TabNote& first = *sel.front();
    Tick end = first.endTick();
    for (auto* n : sel) end = std::max(end, n->endTick());
    first.durationTicks = end - first.startTick;
    syncSeconds(p, first);
    markEdited(first);
    IdSet remove;
    for (size_t i = 1; i < sel.size(); ++i) remove.insert(sel[i]->id);
    deleteNotes(p, remove);
}

void setVelocity(Project& p, const IdSet& ids, double velocity) {
    for (const auto& id : ids) {
        TabNote& n = require(p, id);
        n.velocity = std::clamp(velocity, 0.05, 1.0);
        markEdited(n);
    }
}

void setLocked(Project& p, const IdSet& ids, bool locked) {
    for (const auto& id : ids) require(p, id).locked = locked;
}

std::vector<std::string> pasteNotes(Project& p, const std::vector<TabNote>& clip, Tick atTick) {
    if (clip.empty()) return {};
    Tick first = clip.front().startTick;
    for (const auto& n : clip) first = std::min(first, n.startTick);
    std::vector<std::string> ids;
    for (TabNote n : clip) {
        n.id = newId();
        n.startTick = atTick + (n.startTick - first);
        if (!p.instrument.isValid(n.position)) {
            auto c = candidatePositions(n.pitch, p.instrument);
            if (c.empty()) continue;
            n.position = c.front();
        }
        n.pitch = p.instrument.pitchAt(n.position);
        n.source = NoteSource::Added;
        syncSeconds(p, n);
        ids.push_back(n.id);
        p.notes.push_back(n);
    }
    sortNotes(p.notes);
    return ids;
}

IdSet notesInRange(const Project& p, double t0, double t1) {
    IdSet out;
    for (const auto& n : p.notes) {
        const double s = p.tempoMap.ticksToSeconds(static_cast<double>(n.startTick));
        if (s >= t0 && s < t1) out.insert(n.id);
    }
    return out;
}

}  // namespace fl
