// fl_bench: runs the full analysis on a benchmark recording and scores the tab
// against the hand-made reference (see src/bench/benchmark.h).
//
//   fl_bench benchmark/army_dreamers/reference.json [options]
//     --model <path>      Basic Pitch ONNX model (default: models/basic_pitch.onnx next to the exe)
//     --out <dir>         write <name>.fretlogic, <name>_tab.wav and <name>_compare.wav (L original, R tab)
//     --onset x --frame y --minnote ms --mono   decoding settings
//     --sweep             grid search of decoding settings (model runs once)
//     --stats             confidence and legato feature statistics
//     --legato-csv file   append every legato candidate with its cues and the reference label
//     --fingering-sweep   re-finger the transcribed notes with a grid of fingering weights
//     --fingering-diag    hard-to-play notes and open strings inside high melodies (FL_BENCH_VERBOSE lists them)
//     --min-confidence c  hide notes below c like the app slider (fingering and scores use visible notes)
//     --confidence-csv file   append each tab note's confidence, repetition support and match
//     --guess-instrument file   rank tunings/capos for the transcribed notes (CSV appended to file)
//     --diag              where missed/extra notes come from (FL_BENCH_VERBOSE=1 lists them)
//     --features          labelled feature tables for tuning clean-up rules
//     --window t0,t1      predicted notes next to the reference events in a time window
//     --dump-timing file  beats, notes and reference bar starts as JSON (meter prototyping)
//     --grid n            quantisation grid (4 = 16ths, 8 = 32nds, 6 = 16th triplets)
//     --noonset-amp a     minimum activation of notes without a model onset
//     --min-score f       exit code 2 when note F1 is below f (for CI)
//     --notes file.csv    score notes from another model (onset,offset,pitch[,velocity[,string,fret]],
//                         times relative to the analysed excerpt) instead of Basic Pitch's
//     --notes-level l     raw = those notes (or Basic Pitch's decoder output) without clean-up,
//                         onsets within 35 ms = one event; full (default) = our whole chain
//                         quant = no clean-up rules, but techniques, tempo, quantisation, fingering
//     --dump-clip f.wav   write the analysed audio (the excerpt for references with clip_s)
//     --soft-frame/--soft-onset/--soft-jump   second chance for softly plucked notes (off)
//     --note-model m      basic-pitch (default) or guitar (models/guitar_gaps.onnx, see
//                         tools/fetch_guitar_model.sh); guitar = the app's Guitar model

#include <QCoreApplication>
#include <QDir>
#include <QFile>

#include <algorithm>
#include <set>
#include <chrono>
#include <cstdlib>
#include <cstdio>
#include <string>

#include "analysis/pipeline.h"
#include "analysis/resynth.h"
#include "dsp/timestretch.h"
#include "app/editing.h"
#include "audio/audio_file.h"
#include "bench/benchmark.h"
#include "core/pitch.h"
#include "core/paths.h"
#include "guitar/fingering.h"
#include "guitar/fretboard.h"
#include "guitar/playability.h"
#include "dsp/resample.h"
#include "playback/humanize.h"
#include "playback/karplus.h"
#include "playback/performance.h"
#include "playback/sound.h"
#include "playback/soundfont.h"
#include "playback/voices.h"
#include "project/project_file.h"
#include "tab/pattern_fill.h"
#include "tab/repetition.h"

using namespace fl;

namespace {
// ---- Notes from another model (--notes file.csv) -------------------------------
// CSV, one note per line: onset_s,offset_s,pitch[,velocity 0..1 or -1[,string,fret]]
// (string 1 = high E, fret relative to the capo, -1 = unknown). Lines starting with
// '#' or a letter are skipped. Times are relative to the analysed excerpt.
struct ExtNote {
    double onsetS = 0, offsetS = 0;
    int pitch = 0;
    double velocity = -1;
    int string = -1, fret = -1;
};
std::vector<ExtNote> gExt;
bool gUseExt = false;
bool gPassthrough = false;  // --notes-level quant: no clean-up rules

std::vector<ExtNote> readNotesCsv(const std::filesystem::path& file) {
    QFile f(QString::fromStdString(pathToUtf8(file)));
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) throw std::runtime_error("Cannot read " + pathToUtf8(file));
    std::vector<ExtNote> out;
    while (!f.atEnd()) {
        const QString line = QString::fromUtf8(f.readLine()).trimmed();
        if (line.isEmpty() || line.startsWith('#') || line.at(0).isLetter()) continue;
        const QStringList c = line.split(',');
        if (c.size() < 3) continue;
        ExtNote n;
        n.onsetS = c[0].toDouble();
        n.offsetS = c[1].toDouble();
        n.pitch = c[2].toInt();
        if (c.size() > 3) n.velocity = c[3].toDouble();
        if (c.size() > 5) n.string = c[4].toInt(), n.fret = c[5].toInt();
        if (n.offsetS <= n.onsetS) n.offsetS = n.onsetS + 0.05;
        out.push_back(n);
    }
    std::sort(out.begin(), out.end(), [](const ExtNote& a, const ExtNote& b) { return a.onsetS < b.onsetS; });
    return out;
}

// External notes as decoder output for the full chain. Every note has a real onset
// (onsetStrength 0.9, above repluckOnset); amplitude = velocity when given, else 0.6.
std::vector<RawNote> extToRaw(const std::vector<ExtNote>& ext) {
    std::vector<RawNote> raw;
    for (const ExtNote& e : ext) {
        RawNote r;
        r.startS = e.onsetS;
        r.endS = e.offsetS;
        r.pitch = e.pitch;
        r.amplitude = e.velocity >= 0 ? std::clamp(e.velocity, 0.05, 1.0) : 0.6;
        r.onsetStrength = 0.9;
        raw.push_back(r);
    }
    return raw;
}

// Level "raw": notes straight into the score, no clean-up and no quantisation. Onsets
// within 35 ms form one event (scoreTab compares events). Positions come from the model
// when it gives them (and they agree with the pitch), else from our fingering optimiser.
struct RawLevel {
    std::vector<TabNote> notes;
    int modelPositions = 0;
};
RawLevel rawLevelNotes(const std::vector<ExtNote>& ext, const Instrument& inst) {
    RawLevel r;
    double eventStart = -1e9;
    Tick tick = -static_cast<Tick>(kPPQ);
    bool allModel = !ext.empty();
    for (const ExtNote& e : ext) {
        const auto cands = candidatePositions(e.pitch, inst);
        if (cands.empty()) continue;
        if (e.onsetS - eventStart > 0.035) {
            eventStart = e.onsetS;
            tick += kPPQ;
        }
        TabNote n;
        n.id = "x" + std::to_string(r.notes.size());
        n.pitch = e.pitch;
        n.onsetS = e.onsetS;
        n.durationS = e.offsetS - e.onsetS;
        n.startTick = tick;
        n.durationTicks = kPPQ;
        n.velocity = e.velocity >= 0 ? e.velocity : 0.8;
        n.position = cands.front();
        const FretPosition fp{e.string, e.fret};
        if (e.string > 0 && inst.isValid(fp) && inst.pitchAt(fp) == e.pitch) {
            n.position = fp;
            ++r.modelPositions;
        } else {
            allModel = false;
        }
        r.notes.push_back(n);
    }
    if (!allModel && !r.notes.empty()) {
        const FingeringResult f = optimizeFingering(r.notes, inst, weightsFor(FingeringPreset::Easiest));
        if (f.feasible)
            for (size_t i = 0; i < r.notes.size(); ++i)
                if (!(ext[i].string > 0)) r.notes[i].position = f.positions[i];
    }
    return r;
}

std::vector<ExtNote> rawToExt(const std::vector<RawNote>& raw) {
    std::vector<ExtNote> ext;
    for (const RawNote& r : raw) ext.push_back({r.startS, r.endS, r.pitch, r.amplitude, -1, -1});
    std::sort(ext.begin(), ext.end(), [](const ExtNote& a, const ExtNote& b) { return a.onsetS < b.onsetS; });
    return ext;
}

// Final notes as CSV (onset,offset,pitch,velocity,string,fret) for outside scoring (mir_eval).
std::string gExportNotes;
void exportNotes(const std::vector<TabNote>& notes) {
    if (gExportNotes.empty()) return;
    std::FILE* f = std::fopen(gExportNotes.c_str(), "w");
    if (!f) return;
    std::fprintf(f, "onset,offset,pitch,velocity,string,fret\n");
    for (const TabNote& n : notes)
        std::fprintf(f, "%.4f,%.4f,%d,%.3f,%d,%d\n", n.onsetS, n.onsetS + n.durationS, n.pitch, n.velocity,
                     n.position.string, n.position.fret);
    std::fclose(f);
}

void printRawLevel(const BenchmarkReference& ref, const RawLevel& r, const char* what) {
    const BenchmarkScore sc = scoreTab(ref, r.notes);
    exportNotes(r.notes);
    std::printf("level raw (%s): %zu notes\n", what, r.notes.size());
    std::printf("notes F1 %.3f (P %.3f, R %.3f; %d matched / %d predicted / %d reference)\n", sc.f1, sc.precision,
                sc.recall, sc.matchedNotes, sc.predNotes, sc.refNotes);
    std::printf("string/fret agreement on matched notes: %.3f (%d)%s\n", sc.positionAccuracy, sc.matchedNotes,
                r.modelPositions > 0 ? " [positions from the model]" : " [positions from our fingering]");
}


// Overrides from the command line (negative / 0 = default).
double gNoOnsetAmp = -1.0;
double gSoftFrame = -1.0, gSoftOnset = -1.0, gSoftJump = -1.0;
bool gNoGuitarSalience = false;
bool gNoSamples = false;  // --no-samples: render the tab with the built-in synth
double gMinConf = 0.0;  // --min-confidence: hide notes below this (as the app slider)
int gGrid = 0;
double gStretch = 1.0;  // --stretch s: analyse the recording time-stretched to speed s (0.5 = half speed)
double gLooseHandover = -1.0, gLooseScore = -1.0;  // --loose-handover s, --loose-score z (TechniqueSettings)

struct Run {
    AnalysisSettings settings;
    Project project;
    BenchmarkScore score;
};

Run runOnce(const BenchmarkReference& ref, const AnalysisRequest& base, const AnalysisIntermediate& im,
            const AnalysisSettings& settings, double duration, const TechniqueSettings& tech = {},
            const CleanupSettings* cleanup = nullptr) {
    AnalysisRequest req = base;
    if (cleanup) req.cleanup = *cleanup;
    if (gNoOnsetAmp >= 0) req.cleanup.minAmplitudeWithoutOnset = gNoOnsetAmp;
    if (gSoftFrame >= 0) req.softFrameThreshold = gSoftFrame;
    if (gSoftOnset >= 0) req.softOnsetThreshold = gSoftOnset;
    if (gSoftJump >= 0) req.cleanup.softJump = gSoftJump;
    if (gPassthrough) req.cleanup.passthrough = true;
    if (gNoGuitarSalience) req.measuredGuitarSalience = false;
    req.settings = settings;
    req.techniques = tech;
    if (gLooseHandover >= 0) req.techniques.looseHandoverS = gLooseHandover;
    if (gLooseScore >= 0) req.techniques.looseScoreMin = gLooseScore;
    AnalysisResult result = gUseExt ? decodeAnalysisFromRaw(im, req, extToRaw(gExt)) : decodeAnalysis(im, req);
    if (gStretch != 1.0) {
        // --stretch: the model heard the recording slowed down; back to recording time.
        const double k = gStretch;
        for (DetectedNote& n : result.notes) {
            n.onsetS *= k;
            n.offsetS *= k;
        }
        result.tempo.bpm /= k;
        for (double& t : result.tempo.beatTimes) t *= k;
        result.tempoFromNotes /= k;
        result.analysedStartS *= k;
        result.analysedEndS *= k;
    }
    Run r;
    r.settings = settings;
    r.project.title = ref.title;
    r.project.instrument = ref.instrument;
    r.project.settings.analysis = settings;
    r.project.tempoMap.setTimeSignature(ref.timeSignature);
    if (gGrid > 0) r.project.settings.grid = static_cast<Subdivision>(gGrid);
    r.project.settings.minConfidence = gMinConf;
    applyAnalysis(r.project, result, duration);
    r.score = scoreTab(ref, r.project.notes, gMinConf);
    return r;
}

double percentile(std::vector<double> v, double q) {
    if (v.empty()) return 0.0;
    std::sort(v.begin(), v.end());
    return v[static_cast<size_t>(std::clamp(q, 0.0, 1.0) * static_cast<double>(v.size() - 1))];
}

// --fingering-diag: what makes a tab look strange, counted on the visible notes.
void printFingeringDiag(const BenchmarkReference& ref, const Run& run, double minConf) {
    std::vector<TabNote> notes;
    for (const TabNote& n : run.project.notes)
        if (n.confidence + 1e-9 >= minConf || n.source != NoteSource::Detected) notes.push_back(n);
    const std::vector<NoteDifficulty> d = assessPlayability(notes, ref.instrument);
    int hard = 0, impossible = 0, jumps = 0, stretch = 0, legato = 0;
    for (const NoteDifficulty& x : d) {
        if (x.difficulty < kHardNote) continue;
        ++hard;
        if (x.issue == PlayIssue::SameString || x.issue == PlayIssue::TooManyFingers) ++impossible;
        if (x.issue == PlayIssue::FastJump) ++jumps;
        if (x.issue == PlayIssue::Stretch) ++stretch;
        if (x.issue == PlayIssue::LegatoString) ++legato;
    }
    // Open strings inside a melody that otherwise lies at fret 5 or higher.
    int openHigh = 0;
    std::vector<std::string> openHighAt;
    for (size_t i = 0; i < notes.size(); ++i) {
        const TabNote& n = notes[i];
        if (n.position.fret != 0) continue;
        bool bass = false, chord = false;
        for (const TabNote& o : notes) {
            if (&o == &n) continue;
            if (std::abs(o.onsetS - n.onsetS) < 0.15 && o.pitch < n.pitch) bass = true;
            if (o.startTick == n.startTick) chord = true;
        }
        if (bass && chord) continue;  // a chord tone above a bass: open strings are normal there
        int prevFret = -1, nextFret = -1;
        for (size_t k = i; k-- > 0;) {
            if (n.onsetS - notes[k].onsetS > 0.6) break;
            if (notes[k].position.fret > 0 && notes[k].pitch > n.pitch - 12) { prevFret = notes[k].position.fret; break; }
        }
        for (size_t k = i + 1; k < notes.size(); ++k) {
            if (notes[k].onsetS - n.onsetS > 0.6) break;
            if (notes[k].position.fret > 0 && notes[k].pitch > n.pitch - 12) { nextFret = notes[k].position.fret; break; }
        }
        if (prevFret >= 5 && nextFret >= 5) {
            ++openHigh;
            char buf[96];
            std::snprintf(buf, sizeof buf, "%.2fs %d:0 between frets %d and %d", n.onsetS, n.position.string, prevFret,
                          nextFret);
            openHighAt.push_back(buf);
        }
    }
    std::printf("fingering diag (%zu visible notes): hard %d (impossible %d, fast jumps %d, stretches %d, legato "
                "string %d), open strings in a high melody %d\n",
                notes.size(), hard, impossible, jumps, stretch, legato, openHigh);
    if (std::getenv("FL_BENCH_VERBOSE")) {
        std::vector<size_t> idx;
        for (size_t i = 0; i < notes.size(); ++i)
            if (d[i].difficulty >= kHardNote) idx.push_back(i);
        std::sort(idx.begin(), idx.end(), [&](size_t a, size_t b) { return d[a].difficulty > d[b].difficulty; });
        for (size_t k = 0; k < std::min<size_t>(12, idx.size()); ++k) {
            const TabNote& n = notes[idx[k]];
            std::printf("  hard %.2f  %.2fs  %d:%d  %s: %s\n", d[idx[k]].difficulty, n.onsetS, n.position.string,
                        n.position.fret, describe(d[idx[k]].issue), d[idx[k]].detail.c_str());
        }
        for (const std::string& s : openHighAt) std::printf("  open in high melody: %s\n", s.c_str());
    }
}

// --pattern-csv / --pattern-fill: notes proposed by repeated bars and checked in the audio.
PatternFillSettings gPattern;
void patternFill(const BenchmarkReference& ref, Run& run, const AnalysisIntermediate& im, const std::string& song,
                 const std::string& csv, bool apply) {
    const double start = im.analysedStartS, end = im.analysedEndS;
    const auto cands = patternCandidates(run.project.notes, run.project.tempoMap, im.audio22k, kBasicPitchSampleRate,
                                         start, start, end, gPattern, &im.acts);
    const BenchmarkScore before = scoreTab(ref, run.project.notes, gMinConf);
    int trueCands = 0, accepted = 0, acceptedTrue = 0;
    FILE* f = nullptr;
    if (!csv.empty()) {
        const bool fresh = !std::filesystem::exists(csv);
        f = std::fopen(csv.c_str(), "a");
        if (f && fresh) std::fprintf(f, "song,model,t,pitch,repeats,with,rise,level,refLevel,overtone,accepted,isTrue,mOnset,mFrame\n");
    }
    for (const PatternCandidate& c : cands) {
        // True = adding this note alone matches one more reference note.
        std::vector<TabNote> notes = run.project.notes;
        TabNote n;
        n.id = "pattern";
        n.pitch = c.pitch;
        n.startTick = c.tick;
        n.durationTicks = c.durationTicks;
        n.onsetS = c.timeS;
        n.confidence = 1.0;
        const auto pos = candidatePositions(c.pitch, ref.instrument);
        if (pos.empty()) continue;
        n.position = pos.front();
        notes.push_back(n);
        const BenchmarkScore sc = scoreTab(ref, notes, gMinConf);
        const bool isTrue = sc.matchedNotes > before.matchedNotes;
        trueCands += isTrue;
        accepted += c.accepted;
        acceptedTrue += c.accepted && isTrue;
        if (f)
            std::fprintf(f, "%s,%s,%.3f,%d,%d,%d,%.3f,%.2f,%.2f,%d,%d,%d,%.3f,%.3f\n", song.c_str(),
                         im.guitarModel ? "guitar" : "basic-pitch", c.timeS, c.pitch, c.repeats, c.with, c.rise,
                         c.levelDb, c.refLevelDb, c.overtone ? 1 : 0, c.accepted ? 1 : 0, isTrue ? 1 : 0, c.modelOnset, c.modelFrame);
    }
    if (f) std::fclose(f);
    std::printf("pattern fill: %zu candidates (%d would match a missed note), %d accepted (%d right)\n", cands.size(),
                trueCands, accepted, acceptedTrue);
    if (apply) {
        const int added = fillFromPatterns(run.project, im.audio22k, kBasicPitchSampleRate, start, start, end, gPattern, &im.acts);
        reoptimizeFingering(run.project);
        run.score = scoreTab(ref, run.project.notes, gMinConf);
        std::printf("pattern fill: added %d notes\n", added);
    }
}

// The app's default voice (the sampled steel guitar when the SoundFont is installed).
std::unique_ptr<GuitarVoice> defaultVoice(int sr, const ToneSettings& tone) {
    const std::filesystem::path sf2 =
        utf8ToPath(QCoreApplication::applicationDirPath().toStdString()) / "soundfonts" / "GeneralUser-GS.sf2";
    static std::shared_ptr<const SoundFont> font;
    if (!font && std::filesystem::exists(sf2) && !gNoSamples) font = loadSoundFont(sf2);
    const std::vector<VoiceEntry> voices = voiceCatalog(font != nullptr);
    return makeVoice(voices.front(), font, sr, tone);
}

// --resynth-csv / --resynth: analysis by synthesis. The tab notes and candidate notes (Basic
// Pitch decoded at loose thresholds, not already in the tab) are fitted to the recording as
// rendered guitar notes; a note's fitted gain and the share of its patch it explains say
// whether the recording needs it.
double gRsOnset = 0.3, gRsFrame = 0.2;
ResynthSettings gRs;
void resynthCheck(const BenchmarkReference& ref, Run& run, const AnalysisIntermediate& im, const std::string& song,
                  const std::string& csv, bool apply) {
    const double start = im.analysedStartS;
    const auto t0 = std::chrono::steady_clock::now();
    std::vector<size_t> tabIdx;
    std::vector<ResynthNote> notes;
    for (size_t i = 0; i < run.project.notes.size(); ++i) {
        const TabNote& n = run.project.notes[i];
        if (n.confidence + 1e-9 < gMinConf && n.source == NoteSource::Detected) continue;
        tabIdx.push_back(i);
        notes.push_back({n.pitch, n.onsetS, n.durationS, n.position, false});
    }
    const size_t nTab = notes.size();
    DecodingSettings ds;
    ds.onsetThreshold = gRsOnset;
    ds.frameThreshold = gRsFrame;
    ds.minNoteMs = 60.0;
    ds.minPitch = run.project.instrument.lowestPitch();
    ds.maxPitch = run.project.instrument.highestPitch();
    std::vector<RawNote> raw = decodeNotes(im.acts, ds);
    std::vector<double> candAmp, candOnset;
    for (const RawNote& r : raw) {
        const double t = start + r.startS;
        bool known = false;
        for (const ResynthNote& o : notes)
            if (o.pitch == r.pitch && std::abs(o.onsetS - t) < 0.08) known = true;
        const auto pos = candidatePositions(r.pitch, run.project.instrument);
        if (known || pos.empty()) continue;
        notes.push_back({r.pitch, t, std::max(0.1, r.endS - r.startS), pos.front(), true});
        candAmp.push_back(r.amplitude);
        candOnset.push_back(r.onsetStrength);
    }
    const auto voice = defaultVoice(kBasicPitchSampleRate, SoundSettings{}.tone);
    const std::vector<ResynthFit> fit = fitResynthesis(notes, im.audio22k, kBasicPitchSampleRate, start, *voice,
                                                       run.project.instrument.stringCount(), gRs);
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();

    // Model evidence at a note (times in recording seconds).
    auto bpEvidence = [&](int pitch, double t, double& on, double& frame) {
        on = frame = 0.0;
        const int p = pitch - kBasicPitchMidiOffset;
        if (p < 0 || p >= kBasicPitchPitches || im.acts.frames == 0) return;
        const int f0 = im.acts.frameAt(t - start);
        for (int f = std::max(0, f0 - 2); f <= std::min(im.acts.frames - 1, f0 + 2); ++f)
            on = std::max(on, static_cast<double>(im.acts.onsetAt(f, p)));
        const int f1 = im.acts.frameAt(t - start + 0.1);
        int n = 0;
        for (int f = f0; f < std::min(im.acts.frames, f1); ++f, ++n) frame += im.acts.noteAt(f, p);
        if (n) frame /= n;
    };
    auto guitarEvidence = [&](int pitch, double t, double& on, double& frame) {
        on = frame = -1.0;
        const GuitarRolls& r = im.guitarRolls;
        const int p = pitch - kGuitarModelMidiOffset;
        if (r.frames == 0 || p < 0 || p >= kGuitarModelPitches) return;
        on = frame = 0.0;
        const int f0 = static_cast<int>(std::lround((t - start) * kGuitarModelFps));
        for (int f = std::max(0, f0 - 3); f <= std::min(r.frames - 1, f0 + 3); ++f) on = std::max(on, static_cast<double>(r.at(r.onset, f, p)));
        int n = 0;
        for (int f = std::max(0, f0); f < std::min(r.frames, f0 + 10); ++f, ++n) frame += r.at(r.frame, f, p);
        if (n) frame /= n;
    };
    const auto sup = repetitionSupport(run.project.notes, run.project.tempoMap);
    const BenchmarkScore before = scoreTab(ref, run.project.notes, gMinConf);
    std::vector<bool> isTrue(notes.size(), false);
    for (size_t k = 0; k < nTab; ++k) isTrue[k] = before.noteMatched[tabIdx[k]];
    auto asTabNote = [&](const ResynthNote& c, const char* id) {
        TabNote n;
        n.id = id;
        n.pitch = c.pitch;
        n.onsetS = c.onsetS;
        n.durationS = c.durationS;
        n.startTick = static_cast<Tick>(std::llround(run.project.tempoMap.secondsToTicks(c.onsetS)));
        n.durationTicks = std::max<Tick>(kPPQ / 8, static_cast<Tick>(std::llround(
                                                       run.project.tempoMap.secondsToTicks(c.onsetS + c.durationS))) -
                                                       n.startTick);
        n.position = c.position;
        n.confidence = 1.0;
        n.source = NoteSource::Added;
        return n;
    };
    int trueCands = 0;
    for (size_t k = nTab; k < notes.size(); ++k) {
        std::vector<TabNote> v = run.project.notes;
        v.push_back(asTabNote(notes[k], "rs"));
        isTrue[k] = scoreTab(ref, v, gMinConf).matchedNotes > before.matchedNotes;
        trueCands += isTrue[k];
    }
    if (!csv.empty()) {
        const bool fresh = !std::filesystem::exists(csv);
        if (FILE* f = std::fopen(csv.c_str(), "a")) {
            if (fresh)
                std::fprintf(f, "song,model,kind,t,pitch,dur,conf,amp,onset,gain,relGain,explained,rise,bpOn,bpFrame,"
                                "gOn,gFrame,repeats,support,isTrue\n");
            const char* model = im.guitarModel ? "guitar" : "basic-pitch";
            // Totals for the offline sweep: pred, matched, reference notes.
            std::fprintf(f, "%s,%s,total,%d,%d,%d,0,0,0,0,0,0,0,0,0,0,0,0,0,0\n", song.c_str(), model,
                         before.predNotes, before.matchedNotes, before.refNotes);
            for (size_t k = 0; k < notes.size(); ++k) {
                const bool cand = notes[k].candidate;
                double bOn, bFr, gOn, gFr;
                bpEvidence(notes[k].pitch, notes[k].onsetS, bOn, bFr);
                guitarEvidence(notes[k].pitch, notes[k].onsetS, gOn, gFr);
                const RepetitionSupport rs = cand ? RepetitionSupport{} : sup[tabIdx[k]];
                std::fprintf(f, "%s,%s,%s,%.3f,%d,%.3f,%.3f,%.3f,%.3f,%.4g,%.4f,%.4f,%.4f,%.3f,%.3f,%.3f,%.3f,%d,%.3f,%d\n",
                             song.c_str(), model, cand ? "cand" : "tab", notes[k].onsetS, notes[k].pitch,
                             notes[k].durationS, cand ? -1.0 : run.project.notes[tabIdx[k]].confidence,
                             cand ? candAmp[k - nTab] : -1.0, cand ? candOnset[k - nTab] : -1.0, fit[k].gain,
                             fit[k].relGain, fit[k].explained, fit[k].rise, bOn, bFr, gOn, gFr, rs.repeats, rs.support,
                             isTrue[k] ? 1 : 0);
            }
            std::fclose(f);
        }
    }
    std::printf("resynthesis: %zu tab notes + %zu candidates (%d would match a missed note) fitted in %.1f s\n", nTab,
                notes.size() - nTab, trueCands, secs);
    if (!apply) return;
    std::vector<std::string> remove;
    std::vector<TabNote> add;
    int removedTrue = 0, addedTrue = 0;
    for (size_t k = 0; k < notes.size(); ++k) {
        if (!notes[k].candidate && fit[k].relGain < gRs.removeRelGain && fit[k].explained < gRs.removeExplained) {
            remove.push_back(run.project.notes[tabIdx[k]].id);
            removedTrue += isTrue[k];
        }
        if (notes[k].candidate && fit[k].relGain > gRs.addRelGain && fit[k].explained > gRs.addExplained) {
            add.push_back(asTabNote(notes[k], ("rs" + std::to_string(k)).c_str()));
            addedTrue += isTrue[k];
        }
    }
    auto& v = run.project.notes;
    v.erase(std::remove_if(v.begin(), v.end(),
                           [&](const TabNote& n) { return std::find(remove.begin(), remove.end(), n.id) != remove.end(); }),
            v.end());
    v.insert(v.end(), add.begin(), add.end());
    std::sort(v.begin(), v.end(), [](const TabNote& a, const TabNote& b) { return a.onsetS < b.onsetS; });
    reoptimizeFingering(run.project);
    run.score = scoreTab(ref, run.project.notes, gMinConf);
    std::printf("resynthesis: removed %zu (%d were right), added %zu (%d right): F1 %.3f -> %.3f\n", remove.size(),
                removedTrue, add.size(), addedTrue, before.f1, run.score.f1);
}

// --tta-csv f / --tta: test-time augmentation. The recording is analysed again shifted a
// semitone down and up (resampled: pitch and tempo move together by 2^(1/12)) and delayed
// by half a Basic Pitch frame (another framing). A tab note found again in a variant (same
// pitch, onset within 60 ms after mapping back) gets a vote. ±5 % tempo alone would need a
// time stretch, whose artefacts the models have not seen; it is not used.
void ttaVote(const BenchmarkReference& ref, const Run& run, const AnalysisRequest& base, const AnalysisSettings& s,
             BasicPitchModel& bp, GuitarModel* gm, const std::string& song, const std::string& csv, bool report) {
    struct Variant { int semis; double delayS; };
    const Variant variants[] = {{-1, 0.0}, {1, 0.0}, {0, 128.0 / kBasicPitchSampleRate}};
    const auto t0 = std::chrono::steady_clock::now();
    std::vector<std::vector<DetectedNote>> found;
    for (const Variant& v : variants) {
        AnalysisRequest req = base;
        req.settings = s;
        const double r = std::pow(2.0, v.semis / 12.0);
        if (v.semis != 0)
            req.mono = resampleMono(base.mono, static_cast<int>(std::lround(base.sampleRate * r)), base.sampleRate);
        if (v.delayS > 0) req.mono.insert(req.mono.begin(), static_cast<size_t>(std::lround(v.delayS * base.sampleRate)), 0.f);
        const AnalysisIntermediate imv = computeActivations(req, bp, {}, nullptr, gm);
        AnalysisResult res = decodeAnalysis(imv, req);
        for (DetectedNote& n : res.notes) {
            n.pitch -= v.semis;
            n.onsetS = n.onsetS * r - v.delayS;
            n.offsetS = n.offsetS * r - v.delayS;
        }
        found.push_back(std::move(res.notes));
    }
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    const auto& notes = run.project.notes;
    std::vector<int> votes(notes.size(), 0);
    for (size_t i = 0; i < notes.size(); ++i)
        for (const auto& f : found)
            votes[i] += std::any_of(f.begin(), f.end(), [&](const DetectedNote& d) {
                return d.pitch == notes[i].pitch && std::abs(d.onsetS - notes[i].onsetS) < 0.06;
            });
    // Notes most variants find but the tab lacks.
    int extra = 0, extraTrue = 0;
    const BenchmarkScore before = scoreTab(ref, notes, gMinConf);
    for (const DetectedNote& d : found[0]) {
        int n = 1;
        for (size_t k = 1; k < found.size(); ++k)
            n += std::any_of(found[k].begin(), found[k].end(), [&](const DetectedNote& o) {
                return o.pitch == d.pitch && std::abs(o.onsetS - d.onsetS) < 0.06;
            });
        const bool inTab = std::any_of(notes.begin(), notes.end(), [&](const TabNote& t) {
            return t.pitch == d.pitch && std::abs(t.onsetS - d.onsetS) < 0.08;
        });
        if (n < 3 || inTab) continue;
        const auto pos = candidatePositions(d.pitch, ref.instrument);
        if (pos.empty()) continue;
        std::vector<TabNote> v = notes;
        TabNote t;
        t.id = "tta";
        t.pitch = d.pitch;
        t.onsetS = d.onsetS;
        t.startTick = static_cast<Tick>(std::llround(run.project.tempoMap.secondsToTicks(d.onsetS)));
        t.position = pos.front();
        t.source = NoteSource::Added;
        v.push_back(t);
        ++extra;
        extraTrue += scoreTab(ref, v, gMinConf).matchedNotes > before.matchedNotes;
    }
    if (!csv.empty()) {
        const bool fresh = !std::filesystem::exists(csv);
        if (FILE* f = std::fopen(csv.c_str(), "a")) {
            if (fresh) std::fprintf(f, "song,model,kind,t,pitch,conf,votes,isTrue\n");
            const char* model = gm ? "guitar" : "basic-pitch";
            std::fprintf(f, "%s,%s,total,%d,%d,%d,0,0\n", song.c_str(), model, before.predNotes, before.matchedNotes,
                         before.refNotes);
            for (size_t i = 0; i < notes.size(); ++i)
                if (notes[i].confidence + 1e-9 >= gMinConf || notes[i].source != NoteSource::Detected)
                    std::fprintf(f, "%s,%s,tab,%.3f,%d,%.4f,%d,%d\n", song.c_str(), model, notes[i].onsetS,
                                 notes[i].pitch, notes[i].confidence, votes[i], before.noteMatched[i] ? 1 : 0);
            std::fclose(f);
        }
    }
    if (report) {
        int byVotes[4] = {0, 0, 0, 0}, rightByVotes[4] = {0, 0, 0, 0};
        for (size_t i = 0; i < notes.size(); ++i) {
            ++byVotes[votes[i]];
            rightByVotes[votes[i]] += before.noteMatched[i] ? 1 : 0;
        }
        std::printf("tta: 3 variants in %.1f s; tab notes by votes 0/1/2/3: %d/%d/%d/%d (right %d/%d/%d/%d); "
                    "%d notes all variants find but the tab lacks (%d right)\n",
                    secs, byVotes[0], byVotes[1], byVotes[2], byVotes[3], rightByVotes[0], rightByVotes[1],
                    rightByVotes[2], rightByVotes[3], extra, extraTrue);
    }
}

// --legato-miss: reference hammer-ons, pull-offs and slides the tab does not have at all,
// with what the models saw there (are they recoverable from the activations?).
std::vector<double> referenceTimes(const BenchmarkReference& ref, const Run& run);
void legatoMiss(const BenchmarkReference& ref, const Run& run, const AnalysisIntermediate& im) {
    std::set<std::pair<int, int>> matched;
    for (size_t i = 0; i < run.project.notes.size(); ++i)
        if (run.score.matchedEvent[i] >= 0) matched.insert({run.score.matchedEvent[i], run.score.matchedRef[i]});
    const std::vector<double> evT = referenceTimes(ref, run);
    int total[3] = {0, 0, 0}, missed[3] = {0, 0, 0}, visible[3] = {0, 0, 0};
    const bool verbose = std::getenv("FL_BENCH_VERBOSE") != nullptr;
    for (size_t e = 0; e < ref.events.size(); ++e)
        for (size_t k = 0; k < ref.events[e].notes.size(); ++k) {
            const RefNote& rn = ref.events[e].notes[k];
            if (rn.tied || !isLegato(rn.technique)) continue;
            const int kind = rn.technique == Technique::HammerOn ? 0 : rn.technique == Technique::PullOff ? 1 : 2;
            ++total[kind];
            if (matched.count({static_cast<int>(e), static_cast<int>(k)})) continue;
            ++missed[kind];
            // What did Basic Pitch see at this pitch?
            const int p = rn.pitch - kBasicPitchMidiOffset;
            const double t = evT[e] - im.analysedStartS;
            double on = 0, frame = 0;
            if (p >= 0 && p < kBasicPitchPitches) {
                const int f0 = im.acts.frameAt(t - 0.05), f1 = im.acts.frameAt(t + 0.15);
                for (int f = f0; f < std::min(f1, im.acts.frames); ++f) {
                    on = std::max(on, static_cast<double>(im.acts.onsetAt(f, p)));
                    frame = std::max(frame, static_cast<double>(im.acts.noteAt(f, p)));
                }
            }
            if (frame >= 0.3) ++visible[kind];
            if (verbose) {
                bool samePitchNear = false;
                for (const TabNote& n : run.project.notes)
                    if (n.pitch == rn.pitch && std::abs(n.onsetS - evT[e]) < 0.3) samePitchNear = true;
                std::printf("  missed %s %s at %.2f s (bar %d): BP onset %.2f, frame %.2f%s\n", toString(rn.technique),
                            noteName(rn.pitch).c_str(), evT[e], ref.events[e].bar, on, frame,
                            samePitchNear ? ", same pitch within 0.3 s" : "");
            }
        }
    std::printf("legato notes missed entirely: hammer-on %d/%d, pull-off %d/%d, slide %d/%d; with BP frame >= 0.3 "
                "there: %d, %d, %d\n",
                missed[0], total[0], missed[1], total[1], missed[2], total[2], visible[0], visible[1], visible[2]);
    // Found but not marked: was the note a legato candidate at all, and what did it score?
    std::vector<DetectedNote> det = run.project.detectedNotes;
    for (DetectedNote& d : det) {
        d.onsetS -= im.analysedStartS;
        d.offsetS -= im.analysedStartS;
    }
    const auto cands = legatoCandidates(det, im.acts, im.envelope, {}, &im.audio22k,
                                        im.guitarModel ? &im.guitarRolls : nullptr);
    int unmarked[2] = {0, 0}, notCand[2] = {0, 0}, lowScore[2] = {0, 0}, marked[2] = {0, 0};
    for (size_t i = 0; i < run.project.notes.size(); ++i) {
        if (run.score.matchedEvent[i] < 0) continue;
        const RefNote& rn = ref.events[static_cast<size_t>(run.score.matchedEvent[i])]
                                .notes[static_cast<size_t>(run.score.matchedRef[i])];
        if (rn.technique != Technique::HammerOn && rn.technique != Technique::PullOff) continue;
        const int kind = rn.technique == Technique::HammerOn ? 0 : 1;
        const TabNote& n = run.project.notes[i];
        if (n.technique == Technique::HammerOn || n.technique == Technique::PullOff) {
            ++marked[kind];
            continue;
        }
        ++unmarked[kind];
        size_t di = det.size();
        for (size_t k = 0; k < det.size(); ++k)
            if (det[k].id == n.detectedId) di = k;
        const LegatoCandidate* c = nullptr;
        for (const LegatoCandidate& x : cands)
            if (x.note == di) c = &x;
        if (!c) {
            ++notCand[kind];
            if (verbose) {
                // Why not: the closest earlier note within 5 semitones.
                const DetectedNote* src = nullptr;
                if (di < det.size())
                    for (size_t k = 0; k < det.size(); ++k) {
                        const DetectedNote& m = det[k];
                        if (k == di || std::abs(m.pitch - det[di].pitch) > 5 || m.onsetS >= det[di].onsetS - 0.02) continue;
                        if (!src || std::abs(m.offsetS - det[di].onsetS) < std::abs(src->offsetS - det[di].onsetS)) src = &m;
                    }
                int chord = 0;
                for (const DetectedNote& m : det)
                    if (di < det.size() && &m != &det[di] && std::abs(m.onsetS - det[di].onsetS) < 0.04) ++chord;
                std::printf("  unmarked %s %s at %.2f s: no candidate; nearest source %s ends %+.3f s from the onset, "
                            "%d notes within 40 ms\n",
                            toString(rn.technique), noteName(n.pitch).c_str(), n.onsetS,
                            src ? noteName(src->pitch).c_str() : "-", src ? src->offsetS - det[di].onsetS : 0.0, chord);
            }
        } else {
            ++lowScore[kind];
            if (verbose)
                std::printf("  unmarked %s %s at %.2f s: candidate, score %.2f (jump %.2f, decay %.2f, attack %.2f)\n",
                            toString(rn.technique), noteName(n.pitch).c_str(), n.onsetS, legatoScore(*c), c->jump,
                            c->sourceDecay, c->attack);
        }
    }
    std::printf("legato marks on found notes: hammer-on %d marked, %d not (%d no candidate, %d scored too low); "
                "pull-off %d marked, %d not (%d no candidate, %d scored too low)\n",
                marked[0], unmarked[0], notCand[0], lowScore[0], marked[1], unmarked[1], notCand[1], lowScore[1]);
}

void printStats(const BenchmarkReference& ref, const Run& run, const AnalysisIntermediate& im) {
    const auto& notes = run.project.notes;
    std::printf("\nConfidence filter (hide notes below threshold):\n  min   F1     P      R      notes\n");
    for (double t : {0.0, 0.1, 0.2, 0.3, 0.4, 0.5, 0.6}) {
        const BenchmarkScore s = scoreTab(ref, notes, t);
        std::printf("  %.1f   %.3f  %.3f  %.3f  %d\n", t, s.f1, s.precision, s.recall, s.predNotes);
    }
    std::vector<double> tp, fp;
    for (size_t i = 0; i < notes.size(); ++i) (run.score.noteMatched[i] ? tp : fp).push_back(notes[i].confidence);
    std::printf("Confidence of matched notes: p10 %.2f  median %.2f   unmatched: median %.2f  p90 %.2f\n",
                percentile(tp, 0.1), percentile(tp, 0.5), percentile(fp, 0.5), percentile(fp, 0.9));

    // Legato features, using the alignment to know what the reference says.
    std::vector<double> plucks;
    for (const auto& d : run.project.detectedNotes) plucks.push_back(d.pluck);
    const double median = std::max(1e-6, percentile(plucks, 0.5));
    auto detectedOf = [&](const TabNote& n) -> const DetectedNote* {
        for (const auto& d : run.project.detectedNotes)
            if (d.id == n.detectedId) return &d;
        return nullptr;
    };
    std::vector<double> legRel, legOn, plRel, plOn, legJump, plJump;
    for (size_t i = 0; i < notes.size(); ++i) {
        if (run.score.matchedEvent[i] < 0) continue;
        const RefEvent& e = ref.events[static_cast<size_t>(run.score.matchedEvent[i])];
        if (e.notes.size() != 1) continue;  // single-note events only (legato targets are single)
        const DetectedNote* d = detectedOf(notes[i]);
        if (!d) continue;
        const bool rl = isLegato(e.notes[static_cast<size_t>(run.score.matchedRef[i])].technique);
        (rl ? legRel : plRel).push_back(d->pluck / median);
        (rl ? legOn : plOn).push_back(d->onsetStrength);
        // Energy continuity from the best candidate source note.
        const DetectedNote* src = nullptr;
        for (const auto& m : run.project.detectedNotes) {
            const int iv = std::abs(m.pitch - d->pitch);
            if (iv == 0 || iv > 5 || m.onsetS > d->onsetS - 0.04 || std::abs(m.offsetS - d->onsetS) > 0.08) continue;
            if (!src || std::abs(m.offsetS - d->onsetS) < std::abs(src->offsetS - d->onsetS)) src = &m;
        }
        if (src)
            (rl ? legJump : plJump)
                .push_back(energyJump(im.audio22k, kBasicPitchSampleRate, src->pitch, d->pitch,
                                      d->onsetS - im.analysedStartS));
    }
    std::printf("Single notes, attack/median: legato p25 %.2f p50 %.2f p75 %.2f (%zu)   plucked p10 %.2f p25 %.2f p50 %.2f (%zu)\n",
                percentile(legRel, 0.25), percentile(legRel, 0.5), percentile(legRel, 0.75), legRel.size(),
                percentile(plRel, 0.1), percentile(plRel, 0.25), percentile(plRel, 0.5), plRel.size());
    std::printf("Single notes, model onset:   legato p25 %.2f p50 %.2f p75 %.2f          plucked p10 %.2f p25 %.2f p50 %.2f\n",
                percentile(legOn, 0.25), percentile(legOn, 0.5), percentile(legOn, 0.75), percentile(plOn, 0.1),
                percentile(plOn, 0.25), percentile(plOn, 0.5));
    std::printf("Energy jump (with source):  legato p25 %.2f p50 %.2f p75 %.2f p90 %.2f (%zu)  plucked p10 %.2f p25 %.2f p50 %.2f (%zu)\n",
                percentile(legJump, 0.25), percentile(legJump, 0.5), percentile(legJump, 0.75), percentile(legJump, 0.9),
                legJump.size(), percentile(plJump, 0.1), percentile(plJump, 0.25), percentile(plJump, 0.5),
                plJump.size());
    {
        // Error analysis: what are the unmatched predictions and missed reference notes?
        int harmonic = 0, reonset = 0, semitone = 0, other = 0;
        for (size_t i = 0; i < notes.size(); ++i) {
            if (run.score.noteMatched[i]) continue;
            const TabNote& n = notes[i];
            bool h = false, r = false, st = false;
            for (size_t k = 0; k < notes.size(); ++k) {
                if (k == i || !run.score.noteMatched[k]) continue;
                const TabNote& o = notes[k];
                const double dt = n.onsetS - o.onsetS;
                const int iv = std::abs(n.pitch - o.pitch);
                if (std::abs(dt) < 0.08 && (iv == 12 || iv == 19 || iv == 24 || iv == 7 || iv == 5)) h = true;
                if (dt > 0 && dt < 1.2 && iv == 0) r = true;
                if (std::abs(dt) < 0.08 && iv <= 2 && iv > 0) st = true;
            }
            if (h) ++harmonic;
            else if (r) ++reonset;
            else if (st) ++semitone;
            else ++other;
        }
        std::printf("Unmatched predictions: harmonic/interval of a true note %d, re-onset of a ringing true note %d, "
                    "1-2 semitones off %d, other %d\n", harmonic, reonset, semitone, other);
        std::vector<std::vector<bool>> hit(ref.events.size());
        for (size_t e = 0; e < ref.events.size(); ++e) hit[e].assign(ref.events[e].notes.size(), false);
        for (size_t i = 0; i < notes.size(); ++i)
            if (run.score.matchedEvent[i] >= 0)
                hit[static_cast<size_t>(run.score.matchedEvent[i])][static_cast<size_t>(run.score.matchedRef[i])] = true;
        int repeated = 0, bass = 0, inChord = 0, single = 0;
        int perString[7] = {0, 0, 0, 0, 0, 0, 0};
        for (size_t e = 0; e < ref.events.size(); ++e)
            for (size_t r = 0; r < ref.events[e].notes.size(); ++r) {
                if (hit[e][r] || ref.events[e].notes[r].tied) continue;
                const RefNote& rn = ref.events[e].notes[r];
                perString[std::clamp(rn.position.string, 0, 6)]++;
                bool rep = false;
                if (e > 0)
                    for (const auto& p : ref.events[e - 1].notes)
                        if (p.pitch == rn.pitch) rep = true;
                if (rep) ++repeated;
                else if (rn.position.string >= 5) ++bass;
                else if (ref.events[e].notes.size() > 1) ++inChord;
                else ++single;
            }
        std::printf("Missed reference notes: repeat of the previous event's pitch %d, bass (strings 5-6) %d, in chord %d, "
                    "single %d   per string 1..6: %d %d %d %d %d %d\n", repeated, bass, inChord, single, perString[1],
                    perString[2], perString[3], perString[4], perString[5], perString[6]);
    }
    std::printf("Reference legato notes:\n");
    for (size_t e = 0; e < ref.events.size(); ++e)
        for (size_t r = 0; r < ref.events[e].notes.size(); ++r) {
            const RefNote& rn = ref.events[e].notes[r];
            if (!isLegato(rn.technique)) continue;
            int found = -1;
            for (size_t i = 0; i < notes.size(); ++i)
                if (run.score.matchedEvent[i] == static_cast<int>(e) && run.score.matchedRef[i] == static_cast<int>(r))
                    found = static_cast<int>(i);
            std::printf("  bar %2d %d:%d%s  ", ref.events[e].bar, rn.position.string, rn.position.fret,
                        rn.technique == Technique::HammerOn ? "h" : "p");
            if (found < 0) {
                std::printf("not detected\n");
                continue;
            }
            const TabNote& n = notes[static_cast<size_t>(found)];
            const DetectedNote* d = detectedOf(n);
            std::printf("t=%.2f attack %.2f onset %.2f -> %s (from %d)\n",n.onsetS, d ? d->pluck / median : 0.0,
                        d ? d->onsetStrength : 0.0, toString(n.technique), d ? d->fromPitch : 0);
            if (std::getenv("FL_BENCH_VERBOSE"))
                for (const auto& o : run.project.detectedNotes)
                    if (o.onsetS > n.onsetS - 1.0 && o.onsetS < n.onsetS + 0.1 && std::abs(o.pitch - n.pitch) <= 7)
                        std::printf("       p%d %.2f-%.2f attack %.2f onset %.2f\n", o.pitch, o.onsetS, o.offsetS,
                                    o.pluck / median, o.onsetStrength);
        }
    std::printf("Predicted legato notes:\n");
    for (size_t i = 0; i < notes.size(); ++i) {
        if (!isLegato(notes[i].technique)) continue;
        const DetectedNote* d = detectedOf(notes[i]);
        std::printf("  t=%.2f pitch %d %s from %d attack %.2f onset %.2f  ref: %s\n",notes[i].onsetS, notes[i].pitch,
                    toString(notes[i].technique), d ? d->fromPitch : 0, d ? d->pluck / median : 0.0,
                    d ? d->onsetStrength : 0.0,
                    run.score.matchedEvent[i] < 0
                        ? "unmatched"
                        : (isLegato(ref.events[static_cast<size_t>(run.score.matchedEvent[i])]
                                        .notes[static_cast<size_t>(run.score.matchedRef[i])]
                                        .technique)
                               ? "legato"
                               : "plucked"));
    }
}

// Every legato candidate (techniques.h) with its cues and what the reference says, as CSV
// rows appended to `file` (header written when the file is new). For tuning the legato rule.
void dumpLegatoCandidates(const BenchmarkReference& ref, const Run& run, const AnalysisIntermediate& im,
                          const AnalysisRequest& base, const std::string& song, const std::string& file) {
    // The detected notes in analysis time, as detectTechniques saw them.
    std::vector<DetectedNote> det = run.project.detectedNotes;
    for (DetectedNote& d : det) {
        d.onsetS -= im.analysedStartS;
        d.offsetS -= im.analysedStartS;
    }
    const auto cands = legatoCandidates(det, im.acts, im.envelope, base.techniques, &im.audio22k,
                                        im.guitarModel ? &im.guitarRolls : nullptr);
    const bool fresh = !std::filesystem::exists(file);
    FILE* f = std::fopen(file.c_str(), "a");
    if (!f) return;
    if (fresh)
        std::fprintf(f, "song,model,t,pitch,source,interval,gap,since,attack,glide,jump,decay,bpOnset,bpSrcBefore,"
                        "bpSrcAfter,amp,srcAmp,gOnset,gVel,gSrcVel,gSrcAfter,gNewBefore,predicted,label\n");
    const auto& notes = run.project.notes;
    for (const LegatoCandidate& c : cands) {
        const DetectedNote& n = det[c.note];
        const DetectedNote& s = det[c.source];
        std::string label = "unmatched";
        Technique predicted = Technique::None;
        for (size_t i = 0; i < notes.size(); ++i) {
            if (notes[i].detectedId != n.id) continue;
            predicted = notes[i].technique;
            if (run.score.matchedEvent[i] >= 0)
                label = isLegato(ref.events[static_cast<size_t>(run.score.matchedEvent[i])]
                                     .notes[static_cast<size_t>(run.score.matchedRef[i])]
                                     .technique)
                            ? "legato"
                            : "plucked";
        }
        std::fprintf(f, "%s,%s,%.3f,%d,%d,%d,%.3f,%.3f,%.3f,%d,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%d,%s\n",
                     song.c_str(), im.guitarModel ? "guitar" : "basic-pitch", n.onsetS + im.analysedStartS, n.pitch,
                     s.pitch, c.interval, n.onsetS - s.offsetS, n.onsetS - s.onsetS, c.attack, c.glide, c.jump,
                     c.sourceDecay, c.bpOnset, c.bpSourceBefore, c.bpSourceAfter, n.amplitude, s.amplitude, c.gOnset,
                     c.gVelocity, c.gSourceVelocity, c.gSourceAfter, c.gNewBefore, isLegato(predicted) ? 1 : 0,
                     label.c_str());
    }
    std::fclose(f);
}

// Tuning/capo detection (fingering.h guessInstrument) on the transcribed notes: every
// candidate as CSV rows appended to `file`, and the reference's rank on stdout.
void dumpInstrumentGuess(const BenchmarkReference& ref, const Run& run, const AnalysisIntermediate& im,
                         const std::string& song, const std::string& file) {
    InstrumentGuessSettings gs;
    gs.nonStandardPenalty = 0.0;  // raw costs; the prior is applied when analysing the CSV
    const auto list = guessInstrument(run.project.notes, ref.instrument,
                                      weightsFor(run.project.settings.fingering, run.project.settings.targetPosition), gs);
    const bool fresh = !std::filesystem::exists(file);
    FILE* f = std::fopen(file.c_str(), "a");
    if (!f) return;
    if (fresh) std::fprintf(f, "song,model,tuning,capo,cost,open,isRef\n");
    for (size_t i = 0; i < list.size(); ++i) {
        const auto& g = list[i];
        const bool isRef = g.tuning.openPitches == ref.instrument.tuning.openPitches && g.capo == ref.instrument.capo;
        std::fprintf(f, "%s,%s,%s,%d,%.4f,%.4f,%d\n", song.c_str(), im.guitarModel ? "guitar" : "basic-pitch",
                     g.tuning.name.c_str(), g.capo, g.costPerNote, g.openStringShare, isRef ? 1 : 0);
        if (i < 3 || isRef)
            std::printf("instrument guess %zu: %s capo %d  cost %.3f  open %.2f%s\n", i + 1, g.tuning.name.c_str(), g.capo,
                        g.costPerNote, g.openStringShare, isRef ? "   <- reference" : "");
    }
    std::fclose(f);
}

// Per tab note: confidence, repetition support (tab/repetition.h) and whether it matches
// the reference, as CSV rows appended to `file`.
void dumpConfidence(const BenchmarkReference& ref, const Run& run, const AnalysisIntermediate& im,
                    const std::string& song, const std::string& file) {
    const auto sup = repetitionSupport(run.project.notes, run.project.tempoMap);
    const bool fresh = !std::filesystem::exists(file);
    FILE* f = std::fopen(file.c_str(), "a");
    if (!f) return;
    if (fresh)
        std::fprintf(f, "song,model,t,pitch,confidence,repeats,support,matched,string,fret,refString,refFret,technique\n");
    const auto& notes = run.project.notes;
    for (size_t i = 0; i < notes.size(); ++i) {
        FretPosition rp{0, -1};
        if (run.score.matchedEvent[i] >= 0)
            rp = ref.events[static_cast<size_t>(run.score.matchedEvent[i])]
                     .notes[static_cast<size_t>(run.score.matchedRef[i])]
                     .position;
        std::fprintf(f, "%s,%s,%.3f,%d,%.4f,%d,%.4f,%d,%d,%d,%d,%d,%s\n", song.c_str(),
                     im.guitarModel ? "guitar" : "basic-pitch", notes[i].onsetS, notes[i].pitch, notes[i].confidence,
                     sup[i].repeats, sup[i].support, run.score.noteMatched[i] ? 1 : 0, notes[i].position.string,
                     notes[i].position.fret, rp.string, rp.fret, toString(notes[i].technique));
    }
    std::fclose(f);
}

// Time of each reference event from the matched predictions (interpolated otherwise).
std::vector<double> referenceTimes(const BenchmarkReference& ref, const Run& run) {
    const auto& notes = run.project.notes;
    std::vector<double> evT(ref.events.size(), -1.0);
    for (size_t i = 0; i < notes.size(); ++i)
        if (run.score.matchedEvent[i] >= 0) {
            double& t = evT[static_cast<size_t>(run.score.matchedEvent[i])];
            t = t < 0 ? notes[i].onsetS : std::min(t, notes[i].onsetS);
        }
    for (size_t e = 0; e < evT.size(); ++e) {
        if (evT[e] >= 0) continue;
        size_t a = e, b = e;
        while (a > 0 && evT[a] < 0) --a;
        while (b + 1 < evT.size() && evT[b] < 0) ++b;
        if (evT[a] < 0) evT[e] = evT[b];
        else if (evT[b] < 0) evT[e] = evT[a];
        else evT[e] = evT[a] + (evT[b] - evT[a]) * static_cast<double>(e - a) / static_cast<double>(b - a);
    }
    return evT;
}

// Is the pitch in a reference event within tol seconds of t?
bool refHas(const BenchmarkReference& ref, const std::vector<double>& evT, int pitch, double t, double tol) {
    for (size_t e = 0; e < ref.events.size(); ++e) {
        if (std::abs(evT[e] - t) > tol) continue;
        for (const auto& rn : ref.events[e].notes)
            if (rn.pitch == pitch && !rn.tied) return true;
    }
    return false;
}

// Energy of one frequency in [t0, t1] (Goertzel, Hann window).
double toneEnergy(const std::vector<float>& x, double hz, double t0, double t1) {
    const int sr = kBasicPitchSampleRate;
    const long a = std::max(0L, static_cast<long>(t0 * sr)), b = std::min(static_cast<long>(x.size()), static_cast<long>(t1 * sr));
    if (b - a < 64 || hz >= sr / 2.0) return 0.0;
    const double w = 2 * 3.14159265358979 * hz / sr, c = 2 * std::cos(w);
    double s1 = 0, s2 = 0;
    for (long i = a; i < b; ++i) {
        const double win = 0.5 - 0.5 * std::cos(2 * 3.14159265358979 * static_cast<double>(i - a) / static_cast<double>(b - a - 1));
        const double s0 = x[static_cast<size_t>(i)] * win + c * s1 - s2;
        s2 = s1;
        s1 = s0;
    }
    return (s1 * s1 + s2 * s2 - c * s1 * s2) / static_cast<double>(b - a);
}
double midiToHz(double p) { return 440.0 * std::pow(2.0, (p - 69.0) / 12.0); }
// Prominence of harmonic k of pitch f at time t: E(k f0) / sqrt(E((k-1) f0) E((k+1) f0)).
double harmonicProminence(const std::vector<float>& x, int fPitch, int k, double t) {
    const double f0 = midiToHz(fPitch);
    const double ek = toneEnergy(x, k * f0, t + 0.02, t + 0.14);
    const double lo = toneEnergy(x, (k - 1) * f0, t + 0.02, t + 0.14);
    const double hi = toneEnergy(x, (k + 1) * f0, t + 0.02, t + 0.14);
    return ek / std::max(1e-12, std::sqrt(lo * hi));
}

// Feature statistics with labels from the reference, for tuning the clean-up rules.
void printFeatureStats(const BenchmarkReference& ref, const Run& run, const AnalysisIntermediate& im,
                       const AnalysisSettings& s) {
    const std::vector<double> evT = referenceTimes(ref, run);
    DecodingSettings ds;
    ds.onsetThreshold = s.onsetThreshold;
    ds.frameThreshold = s.frameThreshold;
    ds.minNoteMs = s.minNoteMs;
    ds.minPitch = ref.instrument.lowestPitch() - 1;
    ds.maxPitch = ref.instrument.highestPitch() + 1;
    const std::vector<RawNote> raw = decodeNotes(im.acts, ds);
    const double off = im.analysedStartS;
    std::printf("\nOvertone candidates (raw notes at 12/19/24/28/31 above a sounding note, started together):\n");
    std::printf("  real ratio honset fonset dt     hjump  fpitch hpitch\n");
    for (const RawNote& h : raw) {
        for (const RawNote& f : raw) {
            const int iv = h.pitch - f.pitch;
            if (iv != 12 && iv != 19 && iv != 24 && iv != 28 && iv != 31) continue;
            if (!(f.startS <= h.startS + 0.035 && f.endS > h.startS)) continue;
            const bool together = std::abs(h.startS - f.startS) < 0.06 || h.onsetStrength <= 0.0;
            if (!together) continue;
            const bool real = refHas(ref, evT, h.pitch, h.startS + off, 0.09);
            const double hj = energyJump(im.audio22k, kBasicPitchSampleRate, h.pitch, h.pitch, h.startS);
            const int k = iv == 12 ? 2 : iv == 19 ? 3 : iv == 24 ? 4 : iv == 28 ? 5 : 6;
            const double prom = harmonicProminence(im.audio22k, f.pitch, k, h.startS);
            std::printf("  %d    %.2f  %.2f   %.2f   %+.3f %6.1f  %d     %d  %.3f\n", real ? 1 : 0,
                        h.amplitude / std::max(1e-6, f.amplitude), h.onsetStrength, f.onsetStrength,
                        h.startS - f.startS, hj, f.pitch, h.pitch, prom);
            break;
        }
    }
    // Notes removed by the clean-up, labelled by the reference.
    {
        std::vector<RemovedNote> removed;
        CleanupSettings cs;
        cs.mode = s.mode;
        cs.minPitch = ref.instrument.lowestPitch();
        cs.maxPitch = ref.instrument.highestPitch();
        cs.minNoteS = s.minNoteMs / 1000.0;
        cleanupNotes(raw, im.acts, cs, &im.audio22k, &removed);
        std::printf("\nRemoved by clean-up:\n  kind real onset amp   other  jump   othOnset prom  dip\n");
        for (const RemovedNote& rm : removed) {
            if (rm.reason == RemovedNote::Reason::TooShort || rm.reason == RemovedNote::Reason::NoOnset) continue;
            const RawNote& n = rm.note;
            const bool real = refHas(ref, evT, n.pitch, n.startS + off, 0.09);
            const double jump = energyJump(im.audio22k, kBasicPitchSampleRate, n.pitch, n.pitch, n.startS);
            // strongest onset of a different pitch starting at the same time
            double othOnset = 0;
            for (const RawNote& o : raw)
                if (o.pitch != n.pitch && std::abs(o.startS - n.startS) < 0.035) othOnset = std::max(othOnset, o.onsetStrength);
            double prom = 0;
            const int iv = n.pitch - rm.otherPitch;
            if (rm.reason == RemovedNote::Reason::Overtone) {
                const int k = iv == 12 ? 2 : iv == 19 ? 3 : iv == 24 ? 4 : iv == 28 ? 5 : 6;
                prom = harmonicProminence(im.audio22k, rm.otherPitch, k, n.startS);
            }
            // dip: lowest frame activation of the pitch in the 80 ms before the onset
            double dip = 1.0;
            const int b = n.pitch - kBasicPitchMidiOffset;
            for (int f = im.acts.frameAt(n.startS - 0.08); f < im.acts.frameAt(n.startS); ++f)
                dip = std::min(dip, static_cast<double>(im.acts.noteAt(f, b)));
            std::printf("  %s %d    %.2f  %.2f  p%-3d  %6.1f %.2f     %.2f %.2f  t=%.2f p%d\n",
                        rm.reason == RemovedNote::Reason::ReOnset ? "reon" : "over", real ? 1 : 0, n.onsetStrength,
                        n.amplitude, rm.otherPitch, jump, othOnset, prom, dip, n.startS + off, n.pitch);
        }
    }
    // Short notes the decoder drops: onset peaks whose note is shorter than min length.
    DecodingSettings loose = ds;
    loose.minNoteMs = 20;
    loose.frameThreshold = 0.2;
    const std::vector<RawNote> looseRaw = decodeNotes(im.acts, loose);
    std::printf("\nNotes found only with frame threshold 0.2 / min 20 ms (not in default raw output):\n");
    std::printf("  real onset amp   dur\n");
    for (const RawNote& n : looseRaw) {
        bool inRaw = false;
        for (const RawNote& r : raw)
            if (r.pitch == n.pitch && std::abs(r.startS - n.startS) < 0.05) inRaw = true;
        if (inRaw || n.onsetStrength < 0.5) continue;
        const bool real = refHas(ref, evT, n.pitch, n.startS + off, 0.09);
        bool ringing = false, overtone = false;
        for (const RawNote& r : raw) {
            if (r.pitch == n.pitch && r.startS < n.startS - 0.03 && r.endS > n.startS - 0.03) ringing = true;
            const int iv = n.pitch - r.pitch;
            if ((iv == 12 || iv == 19 || iv == 24) && r.startS < n.startS + 0.04 && r.endS > n.startS) overtone = true;
        }
        const double jump = energyJump(im.audio22k, kBasicPitchSampleRate, n.pitch, n.pitch, n.startS);
        float peakFrame = 0.f;
        for (int f = im.acts.frameAt(n.startS); f < im.acts.frameAt(n.startS + 0.1); ++f)
            peakFrame = std::max(peakFrame, im.acts.noteAt(f, n.pitch - kBasicPitchMidiOffset));
        std::printf("  %d    %.2f  %.2f  %.3f  ring %d over %d jump %7.1f peak %.2f p%d t=%.2f\n", real ? 1 : 0,
                    n.onsetStrength, n.amplitude, n.endS - n.startS, ringing ? 1 : 0, overtone ? 1 : 0, jump,
                    peakFrame, n.pitch, n.startS + off);
    }
}

// Side-by-side view of predicted notes and reference events in a time window.
void printWindow(const BenchmarkReference& ref, const Run& run, double t0, double t1) {
    const std::vector<double> evT = referenceTimes(ref, run);
    std::printf("\nReference events in [%.2f, %.2f]:\n", t0, t1);
    for (size_t e = 0; e < ref.events.size(); ++e) {
        if (evT[e] < t0 || evT[e] > t1) continue;
        std::printf("  #%zu bar %d t~%.2f:", e, ref.events[e].bar, evT[e]);
        for (const auto& n : ref.events[e].notes) std::printf(" %d:%d(p%d)", n.position.string, n.position.fret, n.pitch);
        std::printf("\n");
    }
    std::printf("Predicted notes:\n");
    const auto& notes = run.project.notes;
    for (size_t i = 0; i < notes.size(); ++i) {
        const TabNote& n = notes[i];
        if (n.onsetS < t0 || n.onsetS > t1) continue;
        std::printf("  t=%.3f tick %6lld p%d %d:%d conf %.2f dur %.2f -> %s\n", n.onsetS, static_cast<long long>(n.startTick),
                    n.pitch, n.position.string, n.position.fret, n.confidence, n.durationS,
                    run.score.matchedEvent[i] < 0 ? "unmatched" : ("#" + std::to_string(run.score.matchedEvent[i])).c_str());
    }
}

// Dumps tracked beats, detected notes and reference bar starts (JSON) for offline
// prototyping of meter detection.
void dumpTiming(const BenchmarkReference& ref, const Run& run, const std::string& file) {
    const std::vector<double> evT = referenceTimes(ref, run);
    FILE* f = std::fopen(file.c_str(), "w");
    if (!f) return;
    std::fprintf(f, "{\"beats\": [");
    const auto& b = run.project.analysis.trackedBeats;
    for (size_t i = 0; i < b.size(); ++i) std::fprintf(f, "%s%.4f", i ? "," : "", b[i]);
    std::fprintf(f, "],\n\"notes\": [");
    bool first = true;
    for (const auto& d : run.project.detectedNotes) {
        std::fprintf(f, "%s[%.4f,%.4f,%d,%.3f,%.3f]", first ? "" : ",", d.onsetS, d.offsetS, d.pitch, d.amplitude, d.onsetStrength);
        first = false;
    }
    std::fprintf(f, "],\n\"bars\": [");
    int lastBarIdx = -1;
    first = true;
    // A new bar starts where the play-order bar number changes.
    for (size_t e = 0; e < ref.events.size(); ++e) {
        if (e > 0 && ref.events[e].bar == ref.events[e - 1].bar) continue;
        std::fprintf(f, "%s%.4f", first ? "" : ",", evT[e]);
        first = false;
        ++lastBarIdx;
    }
    std::fprintf(f, "],\n\"time_signature\": [%d,%d]}\n", ref.timeSignature.numerator, ref.timeSignature.denominator);
    std::fclose(f);
}

// Bar lines: how many reference bar starts have a bar line of the tab within 80 ms,
// and the tempo/time signature compared with the reference.
void printMeter(const BenchmarkReference& ref, const Run& run) {
    const std::vector<double> evT = referenceTimes(ref, run);
    std::vector<double> refBars;
    for (size_t e = 0; e < ref.events.size(); ++e)
        if (e == 0 || ref.events[e].bar != ref.events[e - 1].bar) refBars.push_back(evT[e]);
    const TempoMap& tm = run.project.tempoMap;
    std::vector<double> bars;
    for (int k = 0;; ++k) {
        const double t = tm.ticksToSeconds(static_cast<double>(tm.barStartTick(k)));
        if (t > refBars.back() + 5.0 || k > 2000) break;
        bars.push_back(t);
    }
    int hits = 0;
    for (double r : refBars)
        for (double b : bars)
            if (std::abs(b - r) < 0.08) {
                ++hits;
                break;
            }
    const double refBar = (refBars.back() - refBars.front()) / static_cast<double>(refBars.size() - 1);
    const double refBpm = 60.0 / (refBar / ref.timeSignature.numerator * (ref.timeSignature.denominator / 4.0));
    std::printf("meter: %d/%d at %.1f BPM, bar 1 at %.2f s; reference %d/%d at %.1f BPM, bar 1 at %.2f s; "
                "bar lines %d/%zu within 80 ms\n",
                tm.timeSignature().numerator, tm.timeSignature().denominator, tm.averageBpm(), tm.firstBeat(),
                ref.timeSignature.numerator, ref.timeSignature.denominator, refBpm, refBars.front(), hits, refBars.size());
    if (std::getenv("FL_BENCH_VERBOSE")) {
        std::printf("  reference bars:");
        for (double r : refBars) std::printf(" %.2f", r);
        std::printf("\n  predicted bars:");
        for (double b : bars) std::printf(" %.2f", b);
        std::printf("\n");
    }
}

// Where do the errors come from? For every missed reference note: was the pitch in
// the raw decoder output (removed by clean-up), merged into a ringing note, or never
// activated by the model? For every extra note: what is it near in the reference?
void printDiagnosis(const BenchmarkReference& ref, const Run& run, const AnalysisIntermediate& im,
                    const AnalysisSettings& s) {
    const auto& notes = run.project.notes;
    const std::vector<double> evT = referenceTimes(ref, run);
    DecodingSettings ds;
    ds.onsetThreshold = s.onsetThreshold;
    ds.frameThreshold = s.frameThreshold;
    ds.minNoteMs = s.minNoteMs;
    ds.minPitch = ref.instrument.lowestPitch() - 1;
    ds.maxPitch = ref.instrument.highestPitch() + 1;
    const std::vector<RawNote> raw = decodeNotes(im.acts, ds);
    std::vector<RemovedNote> removed;
    {
        CleanupSettings cs;
        cs.mode = s.mode;
        cs.minPitch = ref.instrument.lowestPitch();
        cs.maxPitch = ref.instrument.highestPitch();
        cs.minNoteS = s.minNoteMs / 1000.0;
        cleanupNotes(raw, im.acts, cs, &im.audio22k, &removed);
    }
    const auto& acts = im.acts;
    auto peak = [&](int pitch, double t0, double t1, bool onset) {
        float m = 0.f;
        const int b = pitch - kBasicPitchMidiOffset;
        if (b < 0 || b >= kBasicPitchPitches) return 0.f;
        for (int f = acts.frameAt(t0); f < acts.frames && acts.times[static_cast<size_t>(f)] <= t1; ++f)
            m = std::max(m, onset ? acts.onsetAt(f, b) : acts.noteAt(f, b));
        return m;
    };
    std::vector<std::vector<bool>> hit(ref.events.size());
    for (size_t e = 0; e < ref.events.size(); ++e) hit[e].assign(ref.events[e].notes.size(), false);
    for (size_t i = 0; i < notes.size(); ++i)
        if (run.score.matchedEvent[i] >= 0)
            hit[static_cast<size_t>(run.score.matchedEvent[i])][static_cast<size_t>(run.score.matchedRef[i])] = true;

    int inRaw = 0, mergedRinging = 0, rawRinging = 0, weakOnset = 0, noAct = 0, otherFinal = 0;
    const bool verbose = std::getenv("FL_BENCH_VERBOSE") != nullptr;
    std::printf("\nMissed reference notes (time estimated from aligned neighbours):\n");
    for (size_t e = 0; e < ref.events.size(); ++e)
        for (size_t r = 0; r < ref.events[e].notes.size(); ++r) {
            if (hit[e][r] || ref.events[e].notes[r].tied) continue;
            const RefNote& rn = ref.events[e].notes[r];
            const double t = evT[e] - im.analysedStartS;
            const char* why = "";
            bool finalSame = false, finalRinging = false;
            for (const auto& n : notes) {
                if (n.pitch != rn.pitch) continue;
                const double on = n.onsetS - im.analysedStartS;
                if (std::abs(on - t) < 0.12) finalSame = true;
                else if (on < t && on + n.durationS > t - 0.02) finalRinging = true;
            }
            bool rawStart = false, rawRing = false;
            for (const auto& n : raw) {
                if (n.pitch != rn.pitch) continue;
                if (std::abs(n.startS - t) < 0.12) rawStart = true;
                else if (n.startS < t && n.endS > t - 0.02) rawRing = true;
            }
            const float on = peak(rn.pitch, t - 0.06, t + 0.08, true);
            const float fr = peak(rn.pitch, t - 0.02, t + 0.15, false);
            if (finalSame) { why = "in final tab, aligned elsewhere"; ++otherFinal; }
            else if (rawStart) {
                why = "in raw output, removed by clean-up";
                ++inRaw;
                for (const RemovedNote& rm : removed)
                    if (rm.note.pitch == rn.pitch && std::abs(rm.note.startS - t) < 0.12) {
                        static char buf[96];
                        std::snprintf(buf, sizeof buf, "removed: %s (other p%d, onset %.2f amp %.2f)",
                                      rm.reason == RemovedNote::Reason::ReOnset ? "re-onset" :
                                      rm.reason == RemovedNote::Reason::Overtone ? "overtone" :
                                      rm.reason == RemovedNote::Reason::NoOnset ? "no onset" :
                                      rm.reason == RemovedNote::Reason::SoftNoJump ? "soft, no energy jump" : "too short",
                                      rm.otherPitch, rm.note.onsetStrength, rm.note.amplitude);
                        why = buf;
                    }
            }
            else if (finalRinging) { why = "merged into a ringing note (final)"; ++mergedRinging; }
            else if (rawRing) { why = "merged into a ringing note (raw)"; ++rawRinging; }
            else if (fr >= 0.2) { why = "activated, no onset found"; ++weakOnset; }
            else { why = "not activated"; ++noAct; }
            if (verbose)
                std::printf("  bar %2d t=%6.2f %d:%d p%d  onset %.2f frame %.2f  %s\n", ref.events[e].bar, evT[e],
                            rn.position.string, rn.position.fret, rn.pitch, on, fr, why);
        }
    std::printf("  removed by clean-up %d, merged into ringing note: final %d raw %d, activated without onset %d, "
                "not activated %d, present but aligned elsewhere %d\n",
                inRaw, mergedRinging, rawRinging, weakOnset, noAct, otherFinal);

    // Extra notes: relation to the reference events around them.
    int nearPitch = 0, octaveOf = 0, intervalOf = 0, other = 0;
    std::printf("Extra predicted notes:\n");
    for (size_t i = 0; i < notes.size(); ++i) {
        if (run.score.noteMatched[i]) continue;
        const TabNote& n = notes[i];
        bool samePitchNear = false, octave = false, interval = false;
        for (size_t e = 0; e < ref.events.size(); ++e) {
            if (std::abs(evT[e] - n.onsetS) > 0.6) continue;
            for (const auto& rn : ref.events[e].notes) {
                const int iv = n.pitch - rn.pitch;
                if (iv == 0) samePitchNear = true;
                if (iv == 12 || iv == 24 || iv == -12) octave = true;
                if (iv == 19 || iv == 7 || iv == 28 || iv == 16 || iv == 5) interval = true;
            }
        }
        const char* why = samePitchNear ? "same pitch nearby (timing/split)" : octave ? "octave of a ref note"
                        : interval ? "harmonic interval of a ref note" : "unrelated";
        if (samePitchNear) ++nearPitch;
        else if (octave) ++octaveOf;
        else if (interval) ++intervalOf;
        else ++other;
        if (verbose)
            std::printf("  t=%6.2f p%d %d:%d conf %.2f dur %.2f  %s\n", n.onsetS, n.pitch, n.position.string,
                        n.position.fret, n.confidence, n.durationS, why);
    }
    std::printf("  same pitch nearby %d, octave %d, other harmonic interval %d, unrelated %d\n", nearPitch, octaveOf,
                intervalOf, other);
}

void writeOutputs(const std::filesystem::path& dir, const std::string& name, const Run& run, const AudioData& audio,
                  const std::filesystem::path& mediaPath) {
    std::filesystem::create_directories(dir);
    Project p = run.project;
    AudioReference a;
    a.path = pathToUtf8(std::filesystem::absolute(mediaPath));
    a.absolutePath = a.path;
    a.sampleRate = audio.sampleRate;
    a.channels = audio.channels;
    a.durationS = audio.durationS();
    p.audio = a;
    writeProjectFile(dir / (name + ".fretlogic"), ProjectPackage{p, {}}, "bench");

    const int sr = 44100;
    const SoundSettings sound;  // the app's default sound (tone + reverb)
    // The app's default voice: the sampled steel guitar when the SoundFont is installed.
    const std::filesystem::path sf2 =
        utf8ToPath(QCoreApplication::applicationDirPath().toStdString()) / "soundfonts" / "GeneralUser-GS.sf2";
    std::shared_ptr<const SoundFont> font;
    if (std::filesystem::exists(sf2) && !gNoSamples) font = loadSoundFont(sf2);
    const std::vector<VoiceEntry> voices = voiceCatalog(font != nullptr);
    std::unique_ptr<GuitarVoice> voice = makeVoice(voices.front(), font, sr, sound.tone);
    const auto t0 = std::chrono::steady_clock::now();
    const std::vector<float> tab = renderPerformance(
        humanize(tabToPerformance(visibleNotes(p), p.instrument, p.tempoMap), sound.tone), *voice,
        p.instrument.stringCount(), audio.durationS());
    float peak = 0.f;
    for (float v : tab) peak = std::max(peak, std::abs(v));
    std::printf("Rendered the tab with %s in %.2f s (peak %.2f)\n", voice->name().c_str(),
                std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(), peak);
    writeWav16(dir / (name + "_tab.wav"), applyReverb(tab, sr, sound.reverb), 2, sr);
    std::vector<float> orig = resampleMono(audio.mono(), audio.sampleRate, sr);
    const size_t n = std::max(orig.size(), tab.size());
    std::vector<float> st(2 * n, 0.f);
    for (size_t i = 0; i < n; ++i) {
        st[2 * i] = i < orig.size() ? 0.8f * orig[i] : 0.f;
        st[2 * i + 1] = i < tab.size() ? tab[i] : 0.f;
    }
    writeWav16(dir / (name + "_compare.wav"), st, 2, sr);
    std::printf("Wrote %s (.fretlogic, _tab.wav, _compare.wav)\n", pathToUtf8(dir / name).c_str());
}

}  // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    const QStringList args = app.arguments();
    if (args.size() < 2 || args[1].startsWith("--")) {
        std::fprintf(stderr, "usage: fl_bench <reference.json> [--out dir] [--sweep] [--stats] [--onset x] [--frame y] "
                             "[--minnote ms] [--mono] [--model path] [--min-score f]\n");
        return 1;
    }
    auto value = [&](const char* name) -> QString {
        const int i = static_cast<int>(args.indexOf(name));
        return i > 0 && i + 1 < args.size() ? args[i + 1] : QString();
    };
    try {
        const std::filesystem::path refPath = utf8ToPath(args[1].toStdString());
        const BenchmarkReference ref = loadReference(refPath);
        std::printf("%s: %zu reference events, %d notes, %s, capo %d\n", ref.title.c_str(), ref.events.size(),
                    ref.notes(), ref.instrument.tuning.describe().c_str(), ref.instrument.capo);
        if (!std::filesystem::exists(ref.media)) {
            std::fprintf(stderr, "Media not found: %s\nRun benchmark/fetch_media.sh first.\n", pathToUtf8(ref.media).c_str());
            return 3;
        }
        AudioData audio = loadAudioFile(ref.media);
        if (ref.clipStartS > 0 || ref.clipEndS > 0) {
            // Excerpt: the clip becomes the whole recording (times relative to its start).
            const size_t ch = static_cast<size_t>(audio.channels);
            const size_t a = std::min(audio.frames(), static_cast<size_t>(ref.clipStartS * audio.sampleRate));
            const size_t b = ref.clipEndS > 0
                                 ? std::min(audio.frames(), static_cast<size_t>(ref.clipEndS * audio.sampleRate))
                                 : audio.frames();
            audio.interleaved = std::vector<float>(audio.interleaved.begin() + static_cast<long>(a * ch),
                                                   audio.interleaved.begin() + static_cast<long>(b * ch));
            std::printf("Excerpt %.1f-%.1f s of the recording\n", ref.clipStartS,
                        a / double(audio.sampleRate) + audio.durationS());
        }
        QString model = value("--model");
        if (model.isEmpty()) model = QDir(QCoreApplication::applicationDirPath()).filePath("models/basic_pitch.onnx");

        AnalysisRequest base;
        base.mono = audio.mono();
        base.sampleRate = audio.sampleRate;
        base.instrument = ref.instrument;
        base.modelPath = utf8ToPath(model.toStdString());
        base.settings.noteModel = NoteModel::BasicPitch;  // the app default may differ
        BasicPitchModel bp(base.modelPath);
        const bool guitar = value("--note-model") == "guitar";
        std::unique_ptr<GuitarModel> gm;
        if (guitar) {
            base.settings.noteModel = NoteModel::Guitar;
            gm = std::make_unique<GuitarModel>(
                utf8ToPath(QDir(QCoreApplication::applicationDirPath()).filePath("models/guitar_gaps.onnx").toStdString()));
        } else if (!value("--note-model").isEmpty() && value("--note-model") != "basic-pitch") {
            std::fprintf(stderr, "--note-model must be basic-pitch or guitar\n");
            return 1;
        }
        if (!value("--loose-handover").isEmpty()) gLooseHandover = value("--loose-handover").toDouble();
        if (!value("--loose-score").isEmpty()) gLooseScore = value("--loose-score").toDouble();
        if (!value("--stretch").isEmpty()) {
            gStretch = value("--stretch").toDouble();
            base.mono = timeStretch(base.mono, 1, base.sampleRate, gStretch);
            std::printf("Analysing the recording time-stretched to %.0f %% speed\n", 100 * gStretch);
        }
        const auto t0 = std::chrono::steady_clock::now();
        const AnalysisIntermediate im = computeActivations(base, bp, {}, nullptr, gm.get());
        const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::printf("Model: %.1f s for %.1f s of audio (%s)\n", secs, audio.durationS(),
                    guitar ? "Basic Pitch + guitar model" : "Basic Pitch");

        AnalysisSettings s;
        if (!value("--onset").isEmpty()) s.onsetThreshold = value("--onset").toDouble();
        if (!value("--frame").isEmpty()) s.frameThreshold = value("--frame").toDouble();
        if (!value("--minnote").isEmpty()) s.minNoteMs = value("--minnote").toDouble();
        if (!value("--grid").isEmpty()) gGrid = value("--grid").toInt();
        if (!value("--noonset-amp").isEmpty()) gNoOnsetAmp = value("--noonset-amp").toDouble();
        if (!value("--soft-frame").isEmpty()) gSoftFrame = value("--soft-frame").toDouble();
        if (!value("--soft-onset").isEmpty()) gSoftOnset = value("--soft-onset").toDouble();
        if (!value("--soft-jump").isEmpty()) gSoftJump = value("--soft-jump").toDouble();
        if (args.contains("--mono")) s.mode = AnalysisMode::Monophonic;
        s.noteModel = base.settings.noteModel;
        if (args.contains("--no-techniques")) s.detectTechniques = false;
        gNoGuitarSalience = args.contains("--no-guitar-salience");
        gNoSamples = args.contains("--no-samples");
        if (!value("--min-confidence").isEmpty()) gMinConf = value("--min-confidence").toDouble();
        gExportNotes = value("--export-notes").toStdString();
        if (!value("--dump-clip").isEmpty()) {
            writeWav16(utf8ToPath(value("--dump-clip").toStdString()), audio.interleaved, audio.channels,
                       audio.sampleRate);
            std::printf("Wrote the analysed audio to %s\n", value("--dump-clip").toStdString().c_str());
        }
        const QString level = value("--notes-level").isEmpty() ? QString("full") : value("--notes-level");
        if (!value("--notes").isEmpty()) {
            gExt = readNotesCsv(utf8ToPath(value("--notes").toStdString()));
            std::printf("Notes from %s: %zu\n", value("--notes").toStdString().c_str(), gExt.size());
            if (level == "raw") {
                printRawLevel(ref, rawLevelNotes(gExt, ref.instrument), "model notes, no clean-up");
                return 0;
            }
            gUseExt = true;
            gPassthrough = level == "quant";
            std::printf("level %s: %s techniques, tempo, quantisation and fingering on these notes\n",
                        level.toStdString().c_str(), gPassthrough ? "no clean-up rules;" : "our clean-up,");
        } else if (level == "raw" && im.guitarModel) {
            printRawLevel(ref, rawLevelNotes(rawToExt(im.guitarNotes), ref.instrument), "guitar model notes, no clean-up");
            return 0;
        } else if (level == "raw") {
            AnalysisRequest rq = base;
            rq.settings = s;
            printRawLevel(ref, rawLevelNotes(rawToExt(decodeNotes(im.acts, decodingSettings(rq))), ref.instrument),
                          "Basic Pitch decoder output, no clean-up");
            return 0;
        } else if (level == "quant") {
            gPassthrough = true;  // Basic Pitch notes, no clean-up rules
        }

        if (args.contains("--sweep")) {
            std::vector<Run> runs;
            for (double on : {0.3, 0.4, 0.5, 0.6, 0.7})
                for (double fr : {0.2, 0.3, 0.4, 0.5})
                    for (double mn : {40.0, 60.0, 90.0, 120.0}) {
                        AnalysisSettings x = s;
                        x.onsetThreshold = on;
                        x.frameThreshold = fr;
                        x.minNoteMs = mn;
                        runs.push_back(runOnce(ref, base, im, x, audio.durationS()));
                    }
            std::sort(runs.begin(), runs.end(), [](const Run& a, const Run& b) { return a.score.f1 > b.score.f1; });
            std::printf("onset frame minnote   F1     P      R      pos\n");
            for (size_t i = 0; i < std::min<size_t>(15, runs.size()); ++i) {
                const Run& r = runs[i];
                std::printf("%.2f  %.2f  %5.0f     %.3f  %.3f  %.3f  %.3f\n", r.settings.onsetThreshold,
                            r.settings.frameThreshold, r.settings.minNoteMs, r.score.f1, r.score.precision,
                            r.score.recall, r.score.positionAccuracy);
            }
            s = runs.front().settings;
        }

        if (args.contains("--cleanup-sweep")) {
            std::printf("octave other repluck   F1     P      R      F1@0.6\n");
            for (double oc : {0.8, 0.85, 0.9, 0.95, 1.0})
                for (double ot : {0.5})
                    for (double rj : {4.0, 6.0, 8.0}) {
                        CleanupSettings c;
                        c.overtoneOctaveRatio = oc;
                        c.overtoneOtherRatio = ot;
                        c.repluckJump = rj;
                        const Run r = runOnce(ref, base, im, s, audio.durationS(), {}, &c);
                        const BenchmarkScore f = scoreTab(ref, r.project.notes, 0.6);
                        std::printf("%.2f   %.2f  %.1f      %.3f  %.3f  %.3f  %.3f\n", oc, ot, rj, r.score.f1,
                                    r.score.precision, r.score.recall, f.f1);
                    }
        }
        if (args.contains("--loose-sweep")) {
            std::printf("loose  score   legato P   R      hits pred   note F1\n");
            for (double lh : {0.0, 0.1, 0.15, 0.25, 0.4})
                for (double ls : {0.4, 0.8, 1.2, 1.6}) {
                    if (lh == 0.0 && ls != 0.4) continue;
                    TechniqueSettings t;
                    t.looseHandoverS = lh;
                    t.looseScoreMin = ls;
                    const Run r = runOnce(ref, base, im, s, audio.durationS(), t);
                    std::printf("%.2f   %.1f     %.3f    %.3f  %2d   %2d     %.3f\n", lh, ls, r.score.legatoPrecision,
                                r.score.legatoRecall, r.score.legatoHits, r.score.predLegato, r.score.f1);
                }
        }
        if (args.contains("--legato-sweep")) {
            std::printf("attack handover maxint  P      R      hits pred\n");
            for (double att : {0.7, 0.9, 1.2, 9.0})
                for (double ho : {0.05, 0.08})
                    for (double mi : {1.5, 2.5, 3.5}) {
                        TechniqueSettings t;
                        t.legatoAttackRatio = att;
                        t.handoverS = ho;
                        t.maxLegatoInterval = 3;
                        t.continuityMax = mi;
                        t.legatoOnsetMax = 1.01;
                        const Run r = runOnce(ref, base, im, s, audio.durationS(), t);
                        std::printf("%.2f    %.2f     %.1f     %.3f  %.3f  %d    %d\n", att, ho, mi,
                                    r.score.legatoPrecision, r.score.legatoRecall, r.score.legatoHits,
                                    r.score.predLegato);
                    }
        }
        Run run = runOnce(ref, base, im, s, audio.durationS());
        if (!value("--pf-rise").isEmpty()) gPattern.minRise = value("--pf-rise").toDouble();
        if (!value("--pf-drop").isEmpty()) gPattern.maxLevelDropDb = value("--pf-drop").toDouble();
        if (!value("--pf-support").isEmpty()) gPattern.minSupport = value("--pf-support").toDouble();
        if (!value("--pf-frame").isEmpty()) gPattern.minModelFrame = value("--pf-frame").toDouble();
        if (!value("--pattern-csv").isEmpty() || args.contains("--pattern-fill"))
            patternFill(ref, run, im, refPath.parent_path().filename().string(), value("--pattern-csv").toStdString(),
                        args.contains("--pattern-fill"));
        if (!value("--rs-onset").isEmpty()) gRsOnset = value("--rs-onset").toDouble();
        if (!value("--rs-frame").isEmpty()) gRsFrame = value("--rs-frame").toDouble();
        if (!value("--rs-remove").isEmpty()) {
            const QStringList v = value("--rs-remove").split(",");
            gRs.removeRelGain = v.value(0).toDouble();
            gRs.removeExplained = v.size() > 1 ? v[1].toDouble() : 1.0;
        }
        if (!value("--rs-add").isEmpty()) {
            const QStringList v = value("--rs-add").split(",");
            gRs.addRelGain = v.value(0).toDouble();
            gRs.addExplained = v.size() > 1 ? v[1].toDouble() : 0.0;
        }
        if (!value("--resynth-csv").isEmpty() || args.contains("--resynth"))
            resynthCheck(ref, run, im, refPath.parent_path().filename().string(), value("--resynth-csv").toStdString(),
                         args.contains("--resynth"));
        if (!value("--tta-csv").isEmpty() || args.contains("--tta"))
            ttaVote(ref, run, base, s, bp, gm.get(), refPath.parent_path().filename().string(),
                    value("--tta-csv").toStdString(), true);
        if (args.contains("--fingering-sweep2")) {
            // Height per note vs. climbing per position vs. open treble strings in a high melody.
            std::printf("height climb openMel melStr  string/fret\n");
            for (double h : {0.15, 0.3, 0.45, 0.6})
                for (double cl : {0.0, 0.3, 0.6})
                    for (double om : {0.0, 1.0})
                    for (double mo : {0.0, 0.1, 0.2, 0.4, 0.8}) {
                        FingeringWeights w = weightsFor(run.project.settings.fingering);
                        w.height = h;
                        w.climb = cl;
                        w.openInMelody = om;
                        w.melodyString = mo;
                        Project p = run.project;
                        for (TabNote& n : p.notes) n.locked = false;
                        p.settings.fingering = FingeringPreset::Easiest;
                        const FingeringResult fr = optimizeFingering(p.notes, ref.instrument, w);
                        if (!fr.feasible) continue;
                        for (size_t i = 0; i < p.notes.size(); ++i) p.notes[i].position = fr.positions[i];
                        const BenchmarkScore sc = scoreTab(ref, p.notes);
                        std::printf("%.2f   %.1f   %.1f   %.1f      %.3f\n", h, cl, om, mo, sc.positionAccuracy);
                    }
        }
        if (args.contains("--fingering-sweep")) {
            // Re-finger the same notes with other weights; string/fret agreement only.
            std::printf("height ring  move  open  shift   string/fret\n");
            for (double h : {0.08, 0.15, 0.25, 0.4, 0.6, 0.8})
                for (double rc : {0.4, 0.2, 0.0})
                    for (double mv : {1.0, 0.6})
                        for (double op : {0.25, 0.5}) {
                            FingeringWeights w = weightsFor(run.project.settings.fingering);
                            w.height = h;
                            w.ringingConflict = rc;
                            w.handMovement = mv;
                            w.openString = op;
                            std::vector<TabNote> notes = run.project.notes;
                            for (TabNote& n : notes) n.locked = false;
                            const FingeringResult fr = optimizeFingering(notes, ref.instrument, w);
                            if (!fr.feasible) continue;
                            for (size_t i = 0; i < notes.size(); ++i) notes[i].position = fr.positions[i];
                            const BenchmarkScore sc = scoreTab(ref, notes);
                            std::printf("%.2f   %.1f   %.1f   %.2f  %.1f     %.3f\n", h, rc, mv, op, w.positionShift,
                                        sc.positionAccuracy);
                        }
        }
        std::printf("\nSettings: %s, onset %.2f, frame %.2f, min note %.0f ms\n",
                    s.mode == AnalysisMode::Polyphonic ? "polyphonic" : "monophonic", s.onsetThreshold,
                    s.frameThreshold, s.minNoteMs);
        std::printf("Tempo: %.1f BPM average (%s), %zu tracked beats\n", run.project.tempoMap.averageBpm(),
                    run.project.tempoMap.isConstant() ? "constant" : "variable",
                    run.project.analysis.trackedBeats.size());
        std::printf("%s\n", formatScore(run.score).c_str());
        exportNotes(run.project.notes);
        {
            // Timing: how far the quantised (grid) times are from the played onsets.
            auto gridError = [](const Project& p) {
                double sum = 0;
                for (const auto& n : p.notes)
                    sum += std::abs(p.tempoMap.ticksToSeconds(static_cast<double>(n.startTick)) - n.onsetS);
                return p.notes.empty() ? 0.0 : 1000.0 * sum / static_cast<double>(p.notes.size());
            };
            Project constant = run.project;
            makeTempoConstant(constant, audio.durationS());
            std::printf("grid vs played onset: %.1f ms mean (variable tempo map), %.1f ms (constant %.1f BPM)\n",
                        gridError(run.project), gridError(constant), constant.tempoMap.averageBpm());
        }
        printMeter(ref, run);
        if (args.contains("--stats")) printStats(ref, run, im);
        if (args.contains("--legato-miss")) legatoMiss(ref, run, im);
        if (args.contains("--fingering-diag")) printFingeringDiag(ref, run, gMinConf);
        if (!value("--guess-instrument").isEmpty())
            dumpInstrumentGuess(ref, run, im, refPath.parent_path().filename().string(),
                                value("--guess-instrument").toStdString());
        if (!value("--confidence-csv").isEmpty())
            dumpConfidence(ref, run, im, refPath.parent_path().filename().string(), value("--confidence-csv").toStdString());
        if (!value("--legato-csv").isEmpty())
            dumpLegatoCandidates(ref, run, im, base, refPath.parent_path().filename().string(),
                                 value("--legato-csv").toStdString());
        if (args.contains("--diag")) printDiagnosis(ref, run, im, s);
        if (args.contains("--features")) printFeatureStats(ref, run, im, s);
        if (!value("--dump-timing").isEmpty()) dumpTiming(ref, run, value("--dump-timing").toStdString());
        if (!value("--window").isEmpty()) {
            const QStringList w = value("--window").split(',');
            if (w.size() == 2) printWindow(ref, run, w[0].toDouble(), w[1].toDouble());
        }
        if (!value("--out").isEmpty())
            writeOutputs(utf8ToPath(value("--out").toStdString()), refPath.parent_path().filename().string(), run,
                         audio, ref.media);
        if (!value("--min-score").isEmpty() && run.score.f1 < value("--min-score").toDouble()) return 2;
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
}
