#include "app/editing.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <limits>
#include <map>
#include <unordered_map>
#include <unordered_set>

#include "analysis/confidence_model.h"
#include "dsp/tempo.h"
#include "app/clips.h"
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

std::vector<TabNote> soundingNotes(const Project& p) {
    std::vector<TabNote> out;
    out.reserve(p.notes.size());
    for (const TabNote& n : p.notes)
        if (!n.muted && isVisible(p, n)) out.push_back(n);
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
// The visible note before n on the same string (what the editors draw a slide or slur from;
// a note hidden by the confidence filter does not count).
const TabNote* previousOnString(const Project& p, const TabNote& n) {
    const TabNote* best = nullptr;
    for (const TabNote& o : p.notes) {
        if (&o == &n || o.position.string != n.position.string || o.startTick >= n.startTick || !isVisible(p, o)) continue;
        if (!best || o.startTick > best->startTick) best = &o;
    }
    return best;
}
TabNote* nextOnString(Project& p, const TabNote& n) {
    TabNote* best = nullptr;
    for (TabNote& o : p.notes) {
        if (&o == &n || o.position.string != n.position.string || o.startTick <= n.startTick || !isVisible(p, o)) continue;
        if (!best || o.startTick < best->startTick) best = &o;
    }
    return best;
}
// A hammer-on and a pull-off are one key (H): either counts as "has it".
bool hasTechnique(const TabNote& n, Technique t) {
    if (t == Technique::HammerOn || t == Technique::PullOff)
        return n.technique == Technique::HammerOn || n.technique == Technique::PullOff;
    return n.technique == t;
}
void putTechnique(TabNote& n, Technique t) {
    n.technique = t;
    if (t == Technique::Bend && n.bendSemitones == 0) n.bendSemitones = 2;
    if (t != Technique::Bend) n.bendSemitones = 0;
    if (n.source == NoteSource::Detected) n.source = NoteSource::Edited;
}
}  // namespace

namespace {
// group: which alike group each note is in (Select Alike), so a run on a string never reaches
// from one group into the next; null: one group.
void applyTechnique(Project& p, const IdSet& ids, Technique t, const std::map<std::string, int>* group) {
    std::vector<TabNote*> notes;
    for (const auto& id : ids)
        if (TabNote* n = findNote(p, id)) notes.push_back(n);
    if (notes.empty()) return;
    const bool legato = t == Technique::HammerOn || t == Technique::PullOff || t == Technique::Slide;
    // A selected run on a string (the 2 and the 3 of a hammer-on, several times over with
    // Select Alike): the technique goes on the notes slurred or slid to, and the first note of
    // each run keeps its own (it is not tied to the note before the selection).
    if (legato) {
        std::vector<TabNote*> tails;
        for (TabNote* n : notes)
            if (const TabNote* prev = previousOnString(p, *n);
                prev && ids.count(prev->id) && (!group || group->at(prev->id) == group->at(n->id)))
                tails.push_back(n);
        if (!tails.empty()) {
            if (std::all_of(tails.begin(), tails.end(), [&](const TabNote* n) { return hasTechnique(*n, t); })) {
                for (TabNote* n : notes)
                    if (hasTechnique(*n, t)) putTechnique(*n, Technique::None);
                return;
            }
            notes = tails;
        }
    }
    // A toggle: when every selected note has it already, it is removed, whatever the notes
    // around them are now (a removal never needs a valid previous note).
    if (t == Technique::None ||
        std::all_of(notes.begin(), notes.end(), [&](const TabNote* n) { return hasTechnique(*n, t); })) {
        for (TabNote* n : notes) putTechnique(*n, Technique::None);
        return;
    }
    std::vector<TabNote*> removeFrom;
    std::string error;
    int changed = 0;
    for (TabNote* n : notes) {
        if (hasTechnique(*n, t)) continue;
        if (!legato) {
            putTechnique(*n, t);
            ++changed;
            continue;
        }
        const TabNote* prev = previousOnString(p, *n);
        if (prev && prev->pitch != n->pitch) {
            putTechnique(*n, t == Technique::Slide      ? Technique::Slide
                             : n->pitch > prev->pitch ? Technique::HammerOn
                                                      : Technique::PullOff);
            ++changed;
            continue;
        }
        // The note a slide or slur starts from: the mark is drawn between it and the next
        // note, so the key on either end removes it.
        TabNote* next = nextOnString(p, *n);
        if (next && hasTechnique(*next, t) && !ids.count(next->id)) {
            removeFrom.push_back(next);
            continue;
        }
        error = t == Technique::Slide ? "A slide needs an earlier note on the same string at another fret"
                : !prev               ? "Hammer-on/pull-off needs an earlier note on the same string"
                                      : "Hammer-on/pull-off needs a different fret than the previous note";
    }
    for (TabNote* n : removeFrom) putTechnique(*n, Technique::None);
    if (changed == 0 && removeFrom.empty() && !error.empty()) throw EditError(error);
}
}  // namespace

void setTechnique(Project& p, const IdSet& ids, Technique t) { applyTechnique(p, ids, t, nullptr); }

void setTechnique(Project& p, const std::vector<std::vector<std::string>>& groups, Technique t) {
    IdSet ids;
    std::map<std::string, int> group;
    for (size_t g = 0; g < groups.size(); ++g)
        for (const std::string& id : groups[g]) {
            ids.insert(id);
            group.emplace(id, static_cast<int>(g));
        }
    applyTechnique(p, ids, t, &group);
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

namespace {

double medianInterval(const std::vector<double>& t) {
    std::vector<double> iv;
    for (size_t i = 1; i < t.size(); ++i)
        if (t[i] > t[i - 1]) iv.push_back(t[i] - t[i - 1]);
    if (iv.empty()) return 0.0;
    std::nth_element(iv.begin(), iv.begin() + static_cast<std::ptrdiff_t>(iv.size() / 2), iv.end());
    return iv[iv.size() / 2];
}

// Pulses for notes found by separate analyses (clips, lanes, loop ranges). Every island of
// notes (more than a few seconds without a note between them) is tracked on its own, and the
// stretch between two islands gets even beats, so a part of the recording nobody analysed
// cannot bend the tempo of the rest (nor get a held beat). One island gives the same pulses
// as trackPulses.
PulseTrack sectionPulses(std::vector<DetectedNote> notes, double periodS, double durationS) {
    std::sort(notes.begin(), notes.end(), [](const auto& a, const auto& b) { return a.onsetS < b.onsetS; });
    const double gapS = std::max(2.5, 5.0 * periodS);  // longer than any held (fermata) beat
    std::vector<std::vector<DetectedNote>> islands;
    for (const DetectedNote& d : notes) {
        if (islands.empty() || d.onsetS - islands.back().back().onsetS > gapS) islands.emplace_back();
        islands.back().push_back(d);
    }
    std::vector<double> pulses;
    double lastPeriod = periodS;
    for (const auto& island : islands) {
        const PulseTrack pt = trackPulses(island, periodS, durationS);
        if (pt.pulses.size() < 4 || pt.period <= 0) continue;  // too few notes: the even beats cover it
        const double lo = island.front().onsetS - 0.5 * pt.period, hi = island.back().onsetS + 0.5 * pt.period;
        std::vector<double> own;
        for (double t : pt.pulses)
            if (t >= lo && t <= hi) own.push_back(t);
        if (own.empty()) continue;
        if (!pulses.empty()) {
            const double step = 0.5 * (lastPeriod + pt.period);
            std::erase_if(own, [&](double t) { return t < pulses.back() + 0.5 * step; });
            if (own.empty()) continue;
            const double gap = own.front() - pulses.back();
            const long n = std::max(1L, std::lround(gap / step));
            const double from = pulses.back();
            for (long k = 1; k < n; ++k) pulses.push_back(from + gap * static_cast<double>(k) / static_cast<double>(n));
        }
        pulses.insert(pulses.end(), own.begin(), own.end());
        lastPeriod = pt.period;
    }
    PulseTrack out;
    if (pulses.size() < 4) return trackPulses(notes, periodS, durationS);
    // Out to the start and the end of the recording with the edge beat lengths.
    const double first = pulses[1] - pulses[0], last = pulses[pulses.size() - 1] - pulses[pulses.size() - 2];
    std::vector<double> head;
    for (double t = pulses.front() - first; t > 0.0; t -= first) head.push_back(t);
    std::reverse(head.begin(), head.end());
    pulses.insert(pulses.begin(), head.begin(), head.end());
    while (pulses.back() <= durationS) pulses.push_back(pulses.back() + last);
    out.period = medianInterval(pulses);
    out.pulses = std::move(pulses);
    return out;
}

// Puts whole bars in front of bar 1 until it is at or before `t` (with the first beat length).
// False when bar 1 is already there (or less than half a beat after `t`: a pickup).
bool extendBarsBefore(TempoMap& m, double t) {
    const std::vector<double>& b = m.beatTimes();
    const double period = b[1] - b[0];
    if (period <= 0 || t >= b[0] - 0.5 * period) return false;
    const Tick bar = m.timeSignature().ticksPerBar();
    long k = static_cast<long>(std::ceil((b[0] - t) / period - 1e-9));
    while ((k * kPPQ) % bar != 0) ++k;  // whole bars, so the bar lines stay where they were
    std::vector<double> beats;
    for (long i = k; i >= 1; --i) beats.push_back(b[0] - static_cast<double>(i) * period);
    beats.insert(beats.end(), b.begin(), b.end());
    m = TempoMap(std::move(beats), m.timeSignature());
    return true;
}

// Tempo map, time signature and bar 1 from detected notes. `est` (the audio's beat estimate)
// seeds the pulse length; `sections` tracks the notes island by island (sectionPulses).
void setAnalysedTempo(Project& p, const TempoEstimate& est, double tempoFromNotes, const std::vector<DetectedNote>& notes,
                      double recordingDurationS, bool sections) {
    double firstNote = notes.empty() ? 0.0 : notes.front().onsetS;
    for (const DetectedNote& d : notes) firstNote = std::min(firstNote, d.onsetS);
    TempoChoice choice = chooseTempo(est, tempoFromNotes, firstNote);
    choice.timeSignature = p.tempoMap.timeSignature();
    choice.variable = true;  // follow the performance; "Make tempo constant" straightens it
    std::vector<double> beats = est.beatTimes;
    if (p.settings.analysis.estimateTempo && !std::getenv("FL_BT_OFF")) {
        // Follow the performer: beats from the notes, with a tempo that may drift.
        const double period = 60.0 / (choice.bpm > 0 ? choice.bpm : 120.0);
        const PulseTrack pt =
            sections ? sectionPulses(notes, period, recordingDurationS) : trackPulses(notes, period, recordingDurationS);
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
        const MeterEstimate m = estimateMeter(beats, notes, p.instrument.lowestPitch());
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
    p.analysis.tempoConfidence = est.confidence;
}

}  // namespace

void applyAnalysis(Project& p, const AnalysisResult& result, double recordingDurationS, int sourceLane,
                   bool onlyThatLane) {
    const bool whole = result.analysedStartS <= 0.01 && result.analysedEndS >= recordingDurationS - 0.01;
    const double t0 = result.analysedStartS, t1 = result.analysedEndS;
    // Replace detected notes in the analysed range; keep user work. An analysis of one clip or
    // lane replaces only that lane's notes; the whole mix keeps the notes of lanes it did not
    // listen to (muted or reference only).
    auto unheard = [&](int lane) {
        if (lane < 1) return false;
        const LaneSettings s = laneSettings(p, lane);
        return s.muted || s.reference;
    };
    auto replaced = [&](const TabNote& n) {
        return n.source == NoteSource::Detected && n.onsetS >= t0 && n.onsetS < t1 &&
               (onlyThatLane ? n.sourceLane == sourceLane : !unheard(n.sourceLane));
    };
    if (onlyThatLane) {
        std::unordered_set<std::string> gone;
        for (const TabNote& n : p.notes)
            if (replaced(n)) gone.insert(n.detectedId);
        std::erase_if(p.detectedNotes, [&](const DetectedNote& d) { return gone.contains(d.id); });
    } else {
        std::unordered_set<std::string> keep;
        for (const TabNote& n : p.notes)
            if (n.source == NoteSource::Detected && unheard(n.sourceLane)) keep.insert(n.detectedId);
        std::erase_if(p.detectedNotes,
                      [&](const DetectedNote& d) { return d.onsetS >= t0 && d.onsetS < t1 && !keep.contains(d.id); });
    }
    p.detectedNotes.insert(p.detectedNotes.end(), result.notes.begin(), result.notes.end());
    std::sort(p.detectedNotes.begin(), p.detectedNotes.end(),
              [](const auto& a, const auto& b) { return a.onsetS < b.onsetS; });

    // The tempo. The whole recording in one go: from this analysis. A section (clip, lane or
    // loop range) while the tempo came from sections only (or there is none yet): from every
    // note detected so far, so one section never gives the song a tempo and bar lines that
    // only fit itself. A tempo from the whole recording or set by the user is kept.
    const bool wholeRun = whole && !onlyThatLane;
    const bool fromSections =
        !wholeRun && (!p.analysis.analyzed || (p.tempoFromAnalysis && p.analysis.tempoFromSections));
    if (wholeRun) {
        setAnalysedTempo(p, result.tempo, result.tempoFromNotes, result.notes, recordingDurationS, false);
    } else if (fromSections) {
        TempoEstimate est = result.tempo;  // the first section: its own beat estimate
        const double prior = p.analysis.analyzed ? medianInterval(p.analysis.trackedBeats) : 0.0;
        if (prior > 0) {
            // Later sections keep the pulse length found so far (no tempo octave jumps).
            est.bpm = 60.0 / prior;
            est.beatTimes.clear();
        }
        std::vector<double> onsets;
        for (const DetectedNote& d : p.detectedNotes) onsets.push_back(d.onsetS);
        setAnalysedTempo(p, est, tempoFromOnsets(onsets), p.detectedNotes, recordingDurationS, true);
    }
    bool tempoChanged = wholeRun || fromSections;
    if (tempoChanged) p.analysis.tempoFromSections = fromSections;
    else if (!result.notes.empty()) {
        // A kept tempo whose bar 1 comes after notes of this section: whole bars in front, or
        // those notes would all be squeezed onto the first beat.
        double earliest = result.notes.front().onsetS;
        for (const DetectedNote& d : result.notes) earliest = std::min(earliest, d.onsetS);
        tempoChanged = extendBarsBefore(p.tempoMap, earliest);
    }

    std::erase_if(p.notes, replaced);
    // The notes that stay keep their time in the recording and move onto the new bar lines.
    if (tempoChanged) requantizeProject(p);
    std::vector<TabNote> fresh =
        tabNotesFromDetected(result.notes, p.tempoMap, grid(p), p.instrument, p.settings.analysis.mode);
    for (TabNote& n : fresh) n.sourceLane = sourceLane;
    // Do not add detections that collide with kept notes (in single-note mode, with kept user
    // notes or notes of the same lane).
    for (TabNote& n : fresh) {
        const bool collides = std::any_of(p.notes.begin(), p.notes.end(), [&](const TabNote& o) {
            const bool mono = p.settings.analysis.mode == AnalysisMode::Monophonic &&
                              (o.source != NoteSource::Detected || o.sourceLane == sourceLane);
            return o.startTick == n.startTick && (o.pitch == n.pitch || mono);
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
    p.analysis.tempoFromSections = false;  // the user's tempo: later section analyses keep it
    const double downbeat = p.tempoMap.firstBeat();
    p.tempoMap = TempoMap::constant(bpm, recordingDurationS, downbeat, p.tempoMap.timeSignature());
    p.tempoFromAnalysis = false;
    requantizeProject(p);
}

void makeTempoConstant(Project& p, double recordingDurationS) {
    p.analysis.tempoFromSections = false;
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
    p.analysis.tempoFromSections = false;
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
    p.analysis.tempoFromSections = false;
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
    p.analysis.tempoFromSections = false;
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
    p.analysis.tempoFromSections = false;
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

Tick stepNotes(Project& p, const IdSet& ids, int direction, Tick grid) {
    if (ids.empty() || direction == 0 || grid <= 0) return 0;
    Tick first = std::numeric_limits<Tick>::max();
    for (const auto& id : ids) first = std::min(first, require(p, id).startTick);
    Tick target = 0;
    if (direction > 0) {
        target = (first / grid + 1) * grid;
    } else {
        if (first <= 0) return 0;
        target = (first - 1) / grid * grid;
    }
    const Tick delta = target - first;
    for (const auto& id : ids) {
        const TabNote& n = require(p, id);
        for (const TabNote& o : p.notes)
            if (!ids.count(o.id) && o.position.string == n.position.string && o.startTick == n.startTick + delta)
                throw EditError("Another note starts there on the same string");
    }
    moveNotes(p, ids, delta);
    return delta;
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

std::optional<Tuning> tuningReaching(const Instrument& inst, int pitch) {
    for (const Tuning& t : presetTunings()) {
        if (t.stringCount() != inst.stringCount()) continue;
        Instrument i = inst;
        i.tuning = t;
        if (!candidatePositions(pitch, i).empty()) return t;
    }
    return std::nullopt;
}

int lowestPresetPitch(const Instrument& inst) {
    int low = inst.lowestPitch();
    for (const Tuning& t : presetTunings()) {
        if (t.stringCount() != inst.stringCount()) continue;
        Instrument i = inst;
        i.tuning = t;
        low = std::min(low, i.lowestPitch());
    }
    return low;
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
    setNoteSpans(p, {{id, start, durationTicks}});
}

void setNoteSpans(Project& p, const std::vector<NoteSpan>& spans) {
    for (const NoteSpan& s : spans)
        if (s.durationTicks <= 0) throw EditError("Duration must be positive");
    std::unordered_map<std::string, const NoteSpan*> byId;
    for (const NoteSpan& s : spans) byId[s.id] = &s;
    size_t found = 0;
    bool anyUnlocked = false;
    for (TabNote& n : p.notes) {
        const auto it = byId.find(n.id);
        if (it == byId.end()) continue;
        ++found;
        n.startTick = std::max<Tick>(0, it->second->start);
        n.durationTicks = it->second->durationTicks;
        syncSeconds(p, n);
        markEdited(n);
        anyUnlocked = anyUnlocked || !n.locked;
    }
    if (found != byId.size()) throw EditError("Note not found");
    if (anyUnlocked) optimize(p);  // a longer note may now overlap one on its string
    else sortNotes(p.notes);
}

NoteJunction findJunction(const Project& p, Tick at, const IdSet& among) {
    NoteJunction j;
    j.at = at;
    for (const TabNote& n : p.notes) {
        if (!among.count(n.id)) continue;
        if (n.endTick() == at && n.startTick < at) j.ending.push_back(n.id);
        else if (n.startTick == at && n.durationTicks > 0) j.starting.push_back(n.id);
    }
    return j;
}

std::vector<NoteSpan> junctionSpans(const Project& p, const NoteJunction& j, Tick to, Tick minLength) {
    minLength = std::max<Tick>(1, minLength);
    Tick lo = 0, hi = std::numeric_limits<Tick>::max();
    std::vector<const TabNote*> ending, starting;
    for (const std::string& id : j.ending)
        if (const TabNote* n = findNote(p, id)) {
            ending.push_back(n);
            lo = std::max(lo, n->startTick + minLength);
        }
    for (const std::string& id : j.starting)
        if (const TabNote* n = findNote(p, id)) {
            starting.push_back(n);
            hi = std::min(hi, n->endTick() - minLength);
        }
    if (ending.empty() || starting.empty() || lo > hi) return {};
    to = std::clamp(to, lo, hi);
    std::vector<NoteSpan> out;
    for (const TabNote* n : ending)
        if (to - n->startTick != n->durationTicks) out.push_back({n->id, n->startTick, to - n->startTick});
    for (const TabNote* n : starting)
        if (to != n->startTick) out.push_back({n->id, to, n->endTick() - to});
    return out;
}

int legatoNotes(Project& p, const IdSet& ids) {
    std::vector<Tick> starts;
    for (const TabNote& n : p.notes)
        if (ids.count(n.id)) starts.push_back(n.startTick);
    std::sort(starts.begin(), starts.end());
    starts.erase(std::unique(starts.begin(), starts.end()), starts.end());
    std::vector<NoteSpan> spans;
    for (const TabNote& n : p.notes) {
        if (!ids.count(n.id)) continue;
        const auto next = std::upper_bound(starts.begin(), starts.end(), n.startTick);
        if (next == starts.end()) continue;  // the last notes keep their length
        const Tick d = *next - n.startTick;
        if (d != n.durationTicks) spans.push_back({n.id, n.startTick, d});
    }
    if (spans.empty()) throw EditError("The notes already last until the next one");
    setNoteSpans(p, spans);
    return static_cast<int>(spans.size());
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

bool toggleMuted(Project& p, const IdSet& ids) {
    bool allMuted = true;
    for (const auto& id : ids) allMuted = allMuted && require(p, id).muted;
    for (const auto& id : ids) require(p, id).muted = !allMuted;
    return !allMuted;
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
