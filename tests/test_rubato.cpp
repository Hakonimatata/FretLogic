// Tests for free (rubato) timing: the note-driven pulse tracker, bar phase through
// fermatas, slow rolled chords, and the benchmark rhythm metric.
#include <catch_amalgamated.hpp>
#include <cmath>
#include <set>

#include "analysis/basic_pitch.h"
#include "analysis/pipeline.h"
#include "app/editing.h"
#include "audio/audio_file.h"
#include "bench/benchmark.h"
#include "guitar/fingering.h"
#include "tab/beat_track.h"
#include "tab/meter.h"
#include "tab/quantize.h"
#include "test_helpers.h"

using namespace fl;

namespace {
DetectedNote note(double on, double dur, int pitch, double amp = 0.7, double onset = 0.9) {
    DetectedNote d;
    static int id = 0;
    d.id = "r" + std::to_string(++id);
    d.onsetS = on;
    d.offsetS = on + dur;
    d.pitch = pitch;
    d.amplitude = amp;
    d.onsetStrength = onset;
    d.confidence = 0.9;
    return d;
}

double nearest(const std::vector<double>& v, double t) {
    double best = 1e9;
    for (double x : v) best = std::min(best, std::abs(x - t));
    return best;
}
}  // namespace

TEST_CASE("pulse tracker follows a ritardando") {
    // 32 notes, the gap growing from 0.50 s to 0.75 s (a slow-down of a third).
    std::vector<DetectedNote> notes;
    double t = 1.0;
    for (int i = 0; i < 32; ++i) {
        notes.push_back(note(t, 0.4, i % 4 == 0 ? 45 : 64));
        t += 0.50 + 0.25 * i / 31.0;
    }
    const PulseTrack pt = trackPulses(notes, 0.55, t + 1.0);
    REQUIRE(pt.pulses.size() >= 32);
    for (const auto& n : notes) CHECK(nearest(pt.pulses, n.onsetS) < 0.03);
    CHECK(pt.steadiness > 0.5);
}

TEST_CASE("pulse tracker holds a fermata without losing the tempo after it") {
    std::vector<DetectedNote> notes;
    double t = 0.5;
    for (int i = 0; i < 12; ++i, t += 0.5) notes.push_back(note(t, 0.4, i % 4 == 0 ? 45 : 64));
    t += 1.1;  // the last note before is held 1.6 s instead of 0.5 s
    const double after = t;
    for (int i = 0; i < 12; ++i, t += 0.5) notes.push_back(note(t, 0.4, i % 4 == 0 ? 45 : 64));
    const PulseTrack pt = trackPulses(notes, 0.5, t + 1.0);
    for (const auto& n : notes) CHECK(nearest(pt.pulses, n.onsetS) < 0.03);
    // After the fermata the pulse is back to 0.5 s.
    for (size_t i = 1; i < pt.pulses.size(); ++i)
        if (pt.pulses[i - 1] >= after && pt.pulses[i] < after + 5.0) CHECK(pt.pulses[i] - pt.pulses[i - 1] == Catch::Approx(0.5).margin(0.03));
}

TEST_CASE("meter keeps bar lines on the music after an extra (held) pulse") {
    // 4/4 with the bass on every downbeat; in bar 3 a fermata makes the tracker
    // produce one extra pulse. Bar lines after it must still fall on the bass.
    std::vector<double> p;
    std::vector<DetectedNote> notes;
    double t = 1.0;
    std::vector<double> downbeats;
    for (int bar = 0; bar < 10; ++bar) {
        for (int beat = 0; beat < 4; ++beat) {
            p.push_back(t);
            notes.push_back(note(t, 0.3, 64, 0.5));
            if (beat == 0) {
                notes.push_back(note(t, 1.5, 43, 0.9));
                downbeats.push_back(t);
            }
            t += 0.5;
            if (bar == 2 && beat == 3) {  // held: an empty pulse
                p.push_back(t);
                t += 0.5;
            }
        }
    }
    const MeterEstimate m = estimateMeter(p, notes, 40);
    REQUIRE(m.confident);
    CHECK(m.timeSignature.numerator == 4);
    REQUIRE(m.beats.size() >= 36);
    for (size_t k = 0; k < downbeats.size(); ++k) CHECK(m.beats[4 * k] == Catch::Approx(downbeats[k]));
}

TEST_CASE("slow rolled chords share one position; a fast arpeggio pattern does not") {
    Instrument inst;
    // A slow piece: melody every 0.5 s, and at 4.0 s a chord rolled over 240 ms.
    std::vector<DetectedNote> slow;
    for (int i = 0; i < 8; ++i) slow.push_back(note(0.5 * i, 0.45, 67 + (i % 3)));
    slow.push_back(note(4.00, 1.5, 50));
    slow.push_back(note(4.11, 1.4, 57));
    slow.push_back(note(4.24, 1.3, 65));
    for (int i = 0; i < 8; ++i) slow.push_back(note(6.0 + 0.5 * i, 0.45, 67 + (i % 3)));
    const TempoMap tm = TempoMap::constant(120, 12.0);
    auto tab = tabNotesFromDetected(slow, tm, kPPQ / 4, inst, AnalysisMode::Polyphonic);
    std::set<Tick> rollTicks;
    for (const auto& n : tab)
        if (n.onsetS >= 3.9 && n.onsetS < 4.3) rollTicks.insert(n.startTick);
    CHECK(rollTicks.size() == 1);

    // A fast piece: p-i-m-a in 16ths at 120 BPM (125 ms apart) stays in sequence.
    std::vector<DetectedNote> fast;
    for (int i = 0; i < 32; ++i) {
        const int pat[] = {50, 57, 62, 66};
        fast.push_back(note(1.0 + 0.125 * i, 0.5, pat[i % 4]));
    }
    tab = tabNotesFromDetected(fast, tm, kPPQ / 4, inst, AnalysisMode::Polyphonic);
    std::set<Tick> ticks;
    for (const auto& n : tab) ticks.insert(n.startTick);
    CHECK(ticks.size() == 32);
}

TEST_CASE("benchmark: written rhythm is loaded and scored") {
    const auto ref = loadReference(fltest::sourceDir() / "benchmark" / "loneliness" / "reference.json");
    REQUIRE(ref.hasRhythm);
    CHECK(ref.events.front().startBeat == Catch::Approx(0.0));
    CHECK(ref.events.back().startBeat == Catch::Approx(100.0));  // bar 26 after 25 bars of 4/4
    // A tab with exactly the written rhythm (at half the tempo: eighth = quarter) scores 1.
    std::vector<TabNote> tab;
    for (const RefEvent& e : ref.events)
        for (const RefNote& rn : e.notes) {
            if (rn.tied) continue;
            TabNote n = fltest::tabNote(ref.instrument, rn.position.string, rn.position.fret,
                                        static_cast<Tick>(std::llround(2 * e.startBeat * kPPQ)));
            n.id += "_" + std::to_string(tab.size());
            n.confidence = 0.9;
            tab.push_back(n);
        }
    const BenchmarkScore s = scoreTab(ref, tab);
    CHECK(s.f1 > 0.95);  // grace notes share a tick with their main note
    CHECK(s.rhythmAccuracy == Catch::Approx(1.0));
    CHECK(s.rhythmScale == Catch::Approx(0.5));
}

TEST_CASE("rubato benchmark song: notes, tempo and bar 1", "[benchmark]") {
    const auto refFile = fltest::sourceDir() / "benchmark" / "loneliness" / "reference.json";
    const BenchmarkReference ref = loadReference(refFile);
    if (!std::filesystem::exists(ref.media)) SKIP("benchmark media not downloaded");
    const AudioData audio = loadAudioFile(ref.media);
    AnalysisRequest req;
    req.mono = audio.mono();
    req.sampleRate = audio.sampleRate;
    req.instrument = ref.instrument;
    req.modelPath = fltest::modelPath();
    BasicPitchModel model(req.modelPath);
    const AnalysisResult result = decodeAnalysis(computeActivations(req, model), req);
    Project p;
    p.instrument = ref.instrument;
    p.tempoMap.setTimeSignature(ref.timeSignature);
    applyAnalysis(p, result, audio.durationS());
    const BenchmarkScore s = scoreTab(ref, p.notes);
    INFO(formatScore(s));
    CHECK(s.f1 >= 0.80);
    CHECK(s.positionAccuracy >= 0.93);
    CHECK(s.rhythmAccuracy >= 0.72);
    CHECK(p.tempoMap.timeSignature().numerator == 4);
    CHECK(p.tempoMap.firstBeat() == Catch::Approx(11.76).margin(0.1));  // bar 1 on the first chord
}

TEST_CASE("held-out benchmark songs keep their scores", "[benchmark]") {
    // Round 3: four songs no analysis rule was tuned on (excerpts, see clip_s).
    struct Song {
        const char* name;
        double f1, position;
    };
    for (const Song& song : {Song{"fireflies", 0.88, 0.98}, Song{"sadness_and_sorrow", 0.75, 0.93},
                             Song{"twenty_one_guns", 0.75, 0.96}, Song{"the_odyssey", 0.80, 0.97}}) {
        const auto refFile = fltest::sourceDir() / "benchmark" / song.name / "reference.json";
        const BenchmarkReference ref = loadReference(refFile);
        if (!std::filesystem::exists(ref.media)) continue;  // media not downloaded
        const AudioData audio = loadAudioFile(ref.media);
        std::vector<float> mono = audio.mono();
        const size_t a = std::min(mono.size(), static_cast<size_t>(ref.clipStartS * audio.sampleRate));
        const size_t b = ref.clipEndS > 0 ? std::min(mono.size(), static_cast<size_t>(ref.clipEndS * audio.sampleRate))
                                          : mono.size();
        AnalysisRequest req;
        req.mono.assign(mono.begin() + static_cast<long>(a), mono.begin() + static_cast<long>(b));
        req.sampleRate = audio.sampleRate;
        req.instrument = ref.instrument;
        req.modelPath = fltest::modelPath();
        BasicPitchModel model(req.modelPath);
        const AnalysisResult result = decodeAnalysis(computeActivations(req, model), req);
        Project p;
        p.instrument = ref.instrument;
        p.tempoMap.setTimeSignature(ref.timeSignature);
        applyAnalysis(p, result, static_cast<double>(b - a) / audio.sampleRate);
        const BenchmarkScore s = scoreTab(ref, p.notes);
        INFO(song.name << ": " << formatScore(s));
        CHECK(s.f1 >= song.f1);
        CHECK(s.positionAccuracy >= song.position);
        // Tuning and capo detection finds the reference's (ideas/runde4-resultat.md).
        const auto guess = guessInstrument(p.notes, ref.instrument, weightsFor(p.settings.fingering));
        REQUIRE_FALSE(guess.empty());
        CHECK(guess.front().tuning.openPitches == ref.instrument.tuning.openPitches);
        CHECK(guess.front().capo == ref.instrument.capo);
    }
}

TEST_CASE("the guitar model keeps its benchmark scores", "[.][guitar-model][benchmark]") {
    // Hidden (about 4 minutes): fl_tests "[guitar-model]". Every song with a reference;
    // thresholds about 0.01 below the scores measured when the model was integrated.
    const auto modelFile = fltest::sourceDir() / "resources" / "models" / "guitar_gaps.onnx";
    if (!std::filesystem::exists(modelFile)) SKIP("guitar model not created (tools/fetch_guitar_model.sh)");
    struct Song {
        const char* name;
        double f1, position;
    };
    GuitarModel guitar(modelFile);
    BasicPitchModel model(fltest::modelPath());
    for (const Song& song : {Song{"army_dreamers", 0.935, 0.97}, Song{"loneliness", 0.91, 0.965},
                             Song{"fireflies", 0.925, 0.985}, Song{"sadness_and_sorrow", 0.90, 0.93},
                             Song{"twenty_one_guns", 0.855, 0.975}, Song{"the_odyssey", 0.955, 0.965}}) {
        const auto refFile = fltest::sourceDir() / "benchmark" / song.name / "reference.json";
        const BenchmarkReference ref = loadReference(refFile);
        if (!std::filesystem::exists(ref.media)) continue;  // media not downloaded
        const AudioData audio = loadAudioFile(ref.media);
        std::vector<float> mono = audio.mono();
        const size_t a = std::min(mono.size(), static_cast<size_t>(ref.clipStartS * audio.sampleRate));
        const size_t b = ref.clipEndS > 0 ? std::min(mono.size(), static_cast<size_t>(ref.clipEndS * audio.sampleRate))
                                          : mono.size();
        AnalysisRequest req;
        req.mono.assign(mono.begin() + static_cast<long>(a), mono.begin() + static_cast<long>(b));
        req.sampleRate = audio.sampleRate;
        req.instrument = ref.instrument;
        req.modelPath = fltest::modelPath();
        req.settings.noteModel = NoteModel::Guitar;
        const AnalysisResult result = decodeAnalysis(computeActivations(req, model, {}, nullptr, &guitar), req);
        CHECK(result.model == GuitarModel::description());
        Project p;
        p.instrument = ref.instrument;
        p.settings.analysis = req.settings;
        p.tempoMap.setTimeSignature(ref.timeSignature);
        applyAnalysis(p, result, static_cast<double>(b - a) / audio.sampleRate);
        const BenchmarkScore s = scoreTab(ref, p.notes);
        INFO(song.name << ": " << formatScore(s));
        CHECK(s.f1 >= song.f1);
        CHECK(s.positionAccuracy >= song.position);
    }
}
