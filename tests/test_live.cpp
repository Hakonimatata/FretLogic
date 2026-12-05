#include <catch_amalgamated.hpp>
#include <cmath>

#include "analysis/live.h"
#include "analysis/pipeline.h"
#include "dsp/resample.h"
#include "playback/karplus.h"
#include "test_helpers.h"

using namespace fl;
using Catch::Approx;

namespace {

constexpr int kRate = 48000;

struct Pluck {
    double t;
    int string, fret;
};

// A take at 48 kHz (like a typical audio interface) with plucked notes.
std::vector<float> take(const std::vector<Pluck>& plucks, double lengthS) {
    KarplusStrongGuitar v(guitarProfiles().front(), kRate);
    const Instrument g;
    std::vector<float> x(static_cast<size_t>(lengthS * kRate), 0.f);
    for (const Pluck& p : plucks) {
        PerformanceNote n;
        n.string = p.string;
        n.fret = p.fret;
        n.pitch = g.pitchAt({p.string, p.fret});
        n.durationS = 0.45;
        const auto a = v.renderNote(n, 6);
        const size_t at = static_cast<size_t>(p.t * kRate);
        for (size_t i = 0; i < a.size() && at + i < x.size(); ++i) x[at + i] += 0.6f * a[i];
    }
    return x;
}

bool hasNote(const std::vector<LiveNote>& notes, int pitch, double t, double tol = 0.06) {
    return std::any_of(notes.begin(), notes.end(),
                       [&](const LiveNote& n) { return n.pitch == pitch && std::abs(n.onsetS - t) < tol; });
}

}  // namespace

TEST_CASE("live transcription computes the same activations as the offline analysis") {
    BasicPitchModel model(fltest::modelPath());
    std::vector<Pluck> plucks;
    for (int i = 0; i < 12; ++i) plucks.push_back({0.3 + 0.5 * i, 1 + i % 3, (i * 2) % 8});
    const std::vector<float> x = take(plucks, 6.5);
    LiveTranscriber live(model, kRate, Instrument{});
    const size_t chunk = kRate / 10;  // 100 ms of audio per push, an update every 2-3 pushes
    for (size_t at = 0, n = 0; at < x.size(); at += chunk, ++n) {
        live.push(x.data() + at, std::min(chunk, x.size() - at));
        if (n % 3 == 2) live.update();
    }
    live.update();
    const Activations offline = model.activations(resampleMono(x, kRate, kBasicPitchSampleRate));
    const Activations& a = live.committedActivations();
    REQUIRE(a.frames > 400);  // 2 complete windows (~3.3 s)
    REQUIRE(a.frames <= offline.frames);
    double maxDiff = 0.0;
    for (int f = 0; f < a.frames; ++f) {
        CHECK(a.times[static_cast<size_t>(f)] == Approx(offline.times[static_cast<size_t>(f)]).margin(1e-9));
        for (int p = 0; p < kBasicPitchPitches; ++p)
            maxDiff = std::max(maxDiff, static_cast<double>(std::abs(a.noteAt(f, p) - offline.noteAt(f, p))));
    }
    CHECK(maxDiff < 1e-4);
}

TEST_CASE("live transcription shows a played note within half a second") {
    BasicPitchModel model(fltest::modelPath());
    const Instrument g;
    const std::vector<Pluck> plucks = {{0.5, 3, 2}, {1.2, 2, 3}, {1.9, 1, 0}, {2.6, 2, 1}, {3.3, 3, 0}};
    const std::vector<float> x = take(plucks, 4.0);
    LiveTranscriber live(model, kRate, g);
    size_t pushed = 0;
    auto pushUntil = [&](double t) {
        const size_t end = std::min(x.size(), static_cast<size_t>(t * kRate));
        live.push(x.data() + pushed, end - pushed);
        pushed = end;
        live.update();
    };
    for (const Pluck& p : plucks) {
        pushUntil(p.t + 0.5);
        INFO("note at " << p.t << " s");
        CHECK(hasNote(live.notes(), g.pitchAt({p.string, p.fret}), p.t));
    }
    // Every note has a playable position for its pitch.
    for (const LiveNote& n : live.notes()) CHECK(g.pitchAt(n.position) == n.pitch);
}

TEST_CASE("live transcription freezes old notes in a long take") {
    BasicPitchModel model(fltest::modelPath());
    const Instrument g;
    std::vector<Pluck> plucks;
    for (int i = 0; i < 40; ++i) plucks.push_back({0.4 + 0.5 * i, 1 + (i / 2) % 3, (i * 3) % 7});
    const std::vector<float> x = take(plucks, 21.0);
    LiveTranscriber live(model, kRate, g);
    const size_t chunk = kRate / 4;
    std::vector<LiveNote> early;
    for (size_t at = 0; at < x.size(); at += chunk) {
        live.push(x.data() + at, std::min(chunk, x.size() - at));
        live.update();
        // Notes that started more than kFreezeS + 2 s ago may no longer change.
        const double now = live.durationS();
        std::vector<LiveNote> old;
        for (const LiveNote& n : live.notes())
            if (n.onsetS < now - LiveTranscriber::kFreezeS - 2.0) old.push_back(n);
        if (!early.empty() && old.size() >= early.size())
            CHECK(std::equal(early.begin(), early.end(), old.begin()));
        early = old;
    }
    CHECK(live.durationS() == Approx(21.0).margin(0.01));
    int found = 0;
    for (const Pluck& p : plucks) found += hasNote(live.notes(), g.pitchAt({p.string, p.fret}), p.t) ? 1 : 0;
    CHECK(found >= 38);
}
