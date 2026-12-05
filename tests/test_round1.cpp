// Tests for round 1: techniques, confidence filter, variable tempo, chord snapping,
// benchmark scoring, page layout and project-file round trip of the new fields.
#include <catch_amalgamated.hpp>
#include <QImage>
#include <QPainter>
#include <cmath>
#include <fstream>
#include <numbers>

#include "analysis/basic_pitch.h"
#include "analysis/pipeline.h"
#include "audio/audio_file.h"
#include "analysis/techniques.h"
#include "app/editing.h"
#include "bench/benchmark.h"
#include "export/tab_layout.h"
#include "playback/performance.h"
#include "project/project_file.h"
#include "tab/quantize.h"
#include "test_helpers.h"

using namespace fl;

namespace {
double midiHz(int p) { return 440.0 * std::pow(2.0, (p - 69) / 12.0); }

// Sine of pitch a with amplitude ampA until onset, then pitch b with ampB.
std::vector<float> twoNotes(int a, double ampA, int b, double ampB, double onset, double total, int sr) {
    std::vector<float> x(static_cast<size_t>(total * sr));
    for (size_t i = 0; i < x.size(); ++i) {
        const double t = static_cast<double>(i) / sr;
        const bool second = t >= onset;
        const double f = midiHz(second ? b : a), amp = second ? ampB : ampA;
        x[i] = static_cast<float>(amp * std::sin(2 * std::numbers::pi * f * t));
    }
    return x;
}

Project scale() {
    Project p;
    p.tempoMap = TempoMap::constant(120, 8);
    for (int i = 0; i < 4; ++i) addNote(p, i * kPPQ, 2, 1 + 2 * i, kPPQ);
    return p;
}
}  // namespace

TEST_CASE("energy continuity separates legato from a re-pluck") {
    const int sr = kBasicPitchSampleRate;
    // Legato: the new pitch continues at a similar level.
    const auto legato = twoNotes(57, 0.5, 59, 0.4, 0.5, 1.0, sr);
    // Re-pluck: the old note has decayed, the new one starts loud.
    const auto pluck = twoNotes(57, 0.08, 59, 0.8, 0.5, 1.0, sr);
    const double jl = energyJump(legato, sr, 57, 59, 0.5);
    const double jp = energyJump(pluck, sr, 57, 59, 0.5);
    CHECK(jl < 2.5);
    CHECK(jp > 4.0);
    CHECK(harmonicEnergy(legato, sr, 57, 0.1, 0.4) > 10 * harmonicEnergy(legato, sr, 64, 0.1, 0.4));
}

TEST_CASE("contour glide frames detect a slide path") {
    Activations a;
    a.frames = 12;
    a.contour.assign(static_cast<size_t>(a.frames) * kBasicPitchContourBins, 0.f);
    for (int f = 0; f < a.frames; ++f) a.times.push_back(f * 0.0116);
    auto peak = [&](int f, double midi) {
        const int bin = static_cast<int>(std::lround((midi - kBasicPitchMidiOffset) * 3));
        a.contour[static_cast<size_t>(f) * kBasicPitchContourBins + static_cast<size_t>(bin)] = 0.9f;
    };
    // 60 -> 64 passing through 61, 62, 63 (a slide)
    const double path[] = {60, 60, 60, 61, 62, 62.5, 63, 64, 64, 64, 64, 64};
    for (int f = 0; f < a.frames; ++f) peak(f, path[f]);
    CHECK(glideFrames(a, 60, 64, 0.0, 1.0, 0.25) >= 3);
    // A direct jump (hammer-on) has no frames in between.
    Activations j = a;
    std::fill(j.contour.begin(), j.contour.end(), 0.f);
    for (int f = 0; f < j.frames; ++f) {
        const int bin = ((f < 6 ? 60 : 64) - kBasicPitchMidiOffset) * 3;
        j.contour[static_cast<size_t>(f) * kBasicPitchContourBins + static_cast<size_t>(bin)] = 0.9f;
    }
    CHECK(glideFrames(j, 60, 64, 0.0, 1.0, 0.25) == 0);
}

TEST_CASE("techniques: set, toggle and direction from the previous note") {
    Project p = scale();
    const std::string first = p.notes[0].id, second = p.notes[1].id, third = p.notes[2].id;
    CHECK_THROWS_AS(setTechnique(p, {first}, Technique::HammerOn), EditError);  // nothing before it
    setTechnique(p, {second}, Technique::HammerOn);
    CHECK(findNote(p, second)->technique == Technique::HammerOn);  // fret 1 -> 3 goes up
    setTechnique(p, {second}, Technique::HammerOn);  // toggles off
    CHECK(findNote(p, second)->technique == Technique::None);
    // Lower the third note below the second: "hammer" becomes a pull-off.
    setFret(p, third, 2);
    setTechnique(p, {third}, Technique::HammerOn);
    CHECK(findNote(p, third)->technique == Technique::PullOff);
    setTechnique(p, {first}, Technique::Bend);
    CHECK(findNote(p, first)->technique == Technique::Bend);
    CHECK(findNote(p, first)->bendSemitones == 2);
    setTechnique(p, {first}, Technique::Harmonic);
    CHECK(findNote(p, first)->bendSemitones == 0);
    toggleLetRing(p, {first, second});
    CHECK(findNote(p, first)->letRing);
    CHECK(findNote(p, second)->letRing);
    toggleLetRing(p, {first, second});
    CHECK_FALSE(findNote(p, first)->letRing);

    // Playback: a bend raises the pitch, let ring lengthens the note.
    setTechnique(p, {second}, Technique::Bend);
    toggleLetRing(p, {third});
    const auto perf = tabToPerformance(p.notes, p.instrument, p.tempoMap);
    bool bent = false, rang = false;
    for (const auto& e : perf) {
        if (e.sourceId == second && e.pitch == findNote(p, second)->pitch + 2) bent = true;
        if (e.sourceId == third && e.durationS >= 3.9) rang = true;
    }
    CHECK(bent);
    CHECK(rang);
}

TEST_CASE("confidence filter hides, plays and deletes low-confidence detections") {
    Project p = scale();
    const double conf[] = {0.95, 0.3, 0.6, 0.1};
    for (size_t i = 0; i < p.notes.size(); ++i) {
        p.notes[i].source = NoteSource::Detected;
        p.notes[i].confidence = conf[i];
    }
    p.notes[3].source = NoteSource::Edited;  // edited notes are never hidden
    CHECK(visibleNotes(p).size() == 4);
    setMinConfidence(p, 0.5);
    CHECK(visibleNotes(p).size() == 3);
    CHECK_FALSE(isVisible(p, p.notes[1]));
    CHECK(isVisible(p, p.notes[3]));
    setMinConfidence(p, 7.0);
    CHECK(p.settings.minConfidence == 1.0);
    setMinConfidence(p, 0.5);
    CHECK(deleteHiddenNotes(p) == 1);
    CHECK(p.notes.size() == 3);
    CHECK(p.settings.minConfidence == 0.0);
}

TEST_CASE("chord notes a few ms apart share one start tick") {
    const TempoMap tm = TempoMap::constant(120, 10);
    std::vector<DetectedNote> det;
    // A rolled chord: 0.98, 1.00, 1.03 s straddling a sixteenth boundary at 120 BPM.
    const double onsets[] = {0.98, 1.00, 1.03};
    const int pitches[] = {50, 57, 62};
    for (int i = 0; i < 3; ++i) {
        DetectedNote d;
        d.id = "d" + std::to_string(i);
        d.onsetS = onsets[i];
        d.offsetS = onsets[i] + 0.8;
        d.pitch = pitches[i];
        d.confidence = 0.9;
        det.push_back(d);
    }
    // A separate note 100 ms later stays separate.
    DetectedNote late = det[0];
    late.id = "late";
    late.onsetS = 1.25;
    late.offsetS = 1.6;
    late.pitch = 64;
    det.push_back(late);
    const auto notes = tabNotesFromDetected(det, tm, kPPQ / 4, Instrument{}, AnalysisMode::Polyphonic);
    REQUIRE(notes.size() == 4);
    std::set<Tick> starts;
    for (const auto& n : notes)
        if (n.pitch != 64) starts.insert(n.startTick);
    CHECK(starts.size() == 1);
    CHECK(notes.back().startTick > *starts.begin());
}

TEST_CASE("beat lists: subdivide and thin keep the anchor") {
    const std::vector<double> beats = {0.0, 0.5, 1.1, 1.6, 2.2};
    const auto sub = subdivideBeats(beats, 2);
    REQUIRE(sub.size() == 9);
    CHECK(sub[1] == Catch::Approx(0.25));
    CHECK(sub[3] == Catch::Approx(0.8));
    CHECK(sub.back() == 2.2);
    const auto thin = thinBeats(beats, 2, 1.1);
    CHECK(thin == std::vector<double>{0.0, 1.1, 2.2});
    const auto thinOdd = thinBeats(beats, 2, 0.5);
    CHECK(thinOdd == std::vector<double>{0.5, 1.6});
    CHECK(thinBeats(beats, 1, 0.0) == beats);
}

TEST_CASE("variable tempo: constant, follow the performance and x2 / half") {
    Project p;
    // A performance that speeds up from ~100 to ~120 BPM.
    std::vector<double> beats;
    double t = 0.5;
    for (int i = 0; i < 40; ++i) {
        beats.push_back(t);
        t += 0.6 - 0.1 * i / 39.0;
    }
    p.analysis.trackedBeats = beats;
    p.tempoMap = TempoMap(beats);
    CHECK_FALSE(p.tempoMap.isConstant());
    addNote(p, 8 * kPPQ, 2, 3, kPPQ);
    const double onset = p.notes[0].onsetS;

    makeTempoConstant(p, 30.0);
    CHECK(p.tempoMap.isConstant());
    CHECK(p.tempoMap.averageBpm() > 100);
    CHECK(p.tempoMap.averageBpm() < 120);
    CHECK(p.notes[0].onsetS == Catch::Approx(onset));  // the performance time is kept

    followPerformanceTempo(p, 30.0);
    CHECK_FALSE(p.tempoMap.isConstant());
    const double bpm = p.tempoMap.averageBpm();

    scaleTempo(p, 2, 1, 30.0);
    CHECK_FALSE(p.tempoMap.isConstant());
    CHECK(p.tempoMap.averageBpm() == Catch::Approx(2 * bpm).epsilon(0.05));
    scaleTempo(p, 1, 2, 30.0);
    CHECK(p.tempoMap.averageBpm() == Catch::Approx(bpm).epsilon(0.05));
    // Following the performance keeps the user's (doubled) tempo octave.
    scaleTempo(p, 2, 1, 30.0);
    makeTempoConstant(p, 30.0);
    followPerformanceTempo(p, 30.0);
    CHECK(p.tempoMap.averageBpm() == Catch::Approx(2 * bpm).epsilon(0.1));

    Project none;
    CHECK_THROWS_AS(followPerformanceTempo(none, 30.0), EditError);
}

TEST_CASE("project file keeps techniques, confidence filter and tracked beats") {
    Project p = scale();
    p.notes[1].technique = Technique::HammerOn;
    p.notes[2].technique = Technique::Bend;
    p.notes[2].bendSemitones = 1;
    p.notes[3].letRing = true;
    p.settings.minConfidence = 0.4;
    p.settings.analysis.detectTechniques = false;
    p.analysis.trackedBeats = {0.5, 1.0, 1.52};
    DetectedNote d;
    d.id = "d1";
    d.onsetS = 0.2;
    d.offsetS = 0.6;
    d.pitch = 62;
    d.technique = Technique::Slide;
    d.fromPitch = 60;
    d.pluck = 1.5;
    p.detectedNotes.push_back(d);
    const Project q = projectFromJson(projectToJson(p), kProjectFormatVersion);
    CHECK(q.notes[1].technique == Technique::HammerOn);
    CHECK(q.notes[2].technique == Technique::Bend);
    CHECK(q.notes[2].bendSemitones == 1);
    CHECK(q.notes[3].letRing);
    CHECK_FALSE(q.notes[0].letRing);
    CHECK(q.settings.minConfidence == Catch::Approx(0.4));
    CHECK_FALSE(q.settings.analysis.detectTechniques);
    CHECK(q.analysis.trackedBeats == p.analysis.trackedBeats);
    REQUIRE(q.detectedNotes.size() == 1);
    CHECK(q.detectedNotes[0].technique == Technique::Slide);
    CHECK(q.detectedNotes[0].fromPitch == 60);
    CHECK(q.detectedNotes[0].pluck == Catch::Approx(1.5));
    // New projects default to polyphonic analysis.
    CHECK(Project{}.settings.analysis.mode == AnalysisMode::Polyphonic);
}

TEST_CASE("benchmark: reference parsing and alignment scoring") {
    auto dir = fltest::tempDir("bench");
    {
        std::ofstream f(dir / "reference.json");
        f << R"({"title":"t","tuning":["E2","A2","D3","G3","B3","E4"],"capo":0,"time_signature":[4,4],
                "media":"song.wav","duration_s":10,
                "bars":{"1":["1:0 2:1","3:2","3:4h"],"2":["6:3"]},
                "play_order":[1,2,1]})";
    }
    const BenchmarkReference ref = loadReference(dir / "reference.json");
    CHECK(ref.events.size() == 7);
    CHECK(ref.notes() == 9);
    CHECK(ref.events[2].notes[0].technique == Technique::HammerOn);
    CHECK(ref.events[0].notes.size() == 2);
    CHECK(ref.media == dir / "song.wav");

    // Build a tab equal to the reference, then drop one event and add a wrong note.
    std::vector<TabNote> tab;
    Tick at = 0;
    for (const RefEvent& e : ref.events) {
        for (const RefNote& rn : e.notes) {
            TabNote n = fltest::tabNote(ref.instrument, rn.position.string, rn.position.fret, at);
            n.id += "_" + std::to_string(tab.size());
            n.technique = rn.technique;
            n.confidence = 0.9;
            tab.push_back(n);
        }
        at += kPPQ;
    }
    BenchmarkScore perfect = scoreTab(ref, tab);
    CHECK(perfect.f1 == Catch::Approx(1.0));
    CHECK(perfect.positionAccuracy == Catch::Approx(1.0));
    CHECK(perfect.legatoRecall == Catch::Approx(1.0));

    tab.erase(tab.begin() + 3);  // the 6:3 of event 3
    TabNote extra = fltest::tabNote(ref.instrument, 1, 12, at);
    extra.id = "extra";
    extra.confidence = 0.2;
    tab.push_back(extra);
    const BenchmarkScore s = scoreTab(ref, tab);
    CHECK(s.matchedNotes == 8);
    CHECK(s.recall == Catch::Approx(8.0 / 9.0));
    CHECK(s.precision == Catch::Approx(8.0 / 9.0));
    // The confidence threshold drops the low-confidence extra note.
    const BenchmarkScore f = scoreTab(ref, tab, 0.5);
    CHECK(f.precision == Catch::Approx(1.0));
    CHECK_FALSE(formatScore(s).empty());
    CHECK_THROWS_AS(loadReference(dir / "missing.json"), BenchmarkError);
}

TEST_CASE("page layout: positions, hits and technique engraving") {
    Project p;
    p.title = "Layout";
    p.tempoMap = TempoMap::constant(120, 120);
    for (int bar = 0; bar < 40; ++bar)
        for (int b = 0; b < 4; ++b) addNote(p, bar * 4 * kPPQ + b * kPPQ, 1 + b % 3, 2 + b, kPPQ);
    p.notes[1].technique = Technique::HammerOn;
    p.notes[5].technique = Technique::Harmonic;
    p.notes[6].letRing = true;
    TabLayout layout(p, p.notes);
    CHECK(layout.barCount() == 40);
    CHECK(layout.pageCount() >= 1);
    CHECK(layout.noteBoxes().size() == p.notes.size());

    // Every note box maps back to its own note through hit().
    int hits = 0;
    for (const auto& box : layout.noteBoxes()) {
        const TabNote& n = layout.notes()[box.note];
        const auto h = layout.hit(box.page, box.x, box.y);
        if (h && h->second == n.position.string && std::abs(h->first - static_cast<double>(n.startTick)) < kPPQ / 2.0) ++hits;
    }
    CHECK(hits == static_cast<int>(layout.noteBoxes().size()));

    // position() is monotonic through the piece.
    auto a = layout.position(0), b = layout.position(4 * kPPQ), c = layout.position(39 * 4 * kPPQ);
    REQUIRE(a);
    REQUIRE(b);
    REQUIRE(c);
    CHECK(b->x > a->x);
    CHECK((c->page > a->page || c->y > a->y));

    // Paints without crashing and puts ink on the page.
    QImage img(420, 594, QImage::Format_RGB32);
    img.fill(Qt::white);
    {
        QPainter painter(&img);
        layout.paintPage(painter, 0, 2.0, EngraveStyle{});
    }
    int dark = 0;
    for (int y = 0; y < img.height(); ++y)
        for (int x = 0; x < img.width(); ++x)
            if (qGray(img.pixel(x, y)) < 128) ++dark;
    CHECK(dark > 1000);
}

TEST_CASE("benchmark song transcribes with good accuracy", "[benchmark]") {
    // Needs benchmark/media (run benchmark/fetch_media.sh); skipped otherwise.
    const auto refFile = fltest::sourceDir() / "benchmark" / "army_dreamers" / "reference.json";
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
    CHECK(s.f1 >= 0.84);
    CHECK(s.positionAccuracy >= 0.93);
    CHECK(s.legatoHits >= 8);
    // Meter and tempo octave: 3/4 at ~66 BPM with bar 1 on the first note.
    CHECK(p.tempoMap.timeSignature().numerator == 3);
    CHECK(p.tempoMap.averageBpm() == Catch::Approx(66.0).epsilon(0.05));
    CHECK(std::abs(p.tempoMap.firstBeat() - 0.57) < 0.08);
}
