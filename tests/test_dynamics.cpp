#include <catch_amalgamated.hpp>

#include "analysis/dynamics.h"
#include "playback/karplus.h"
#include "playback/performance.h"

using namespace fl;

TEST_CASE("played dynamics are measured per note") {
    const int sr = 22050;
    KarplusStrongGuitar voice(guitarProfiles().front(), sr);
    struct N {
        int string, fret, pitch;
        double t, v;
    };
    // A melody with accents and soft notes, and a chord with a soft inner voice.
    const std::vector<N> plan = {{1, 0, 64, 0.2, 1.0}, {2, 1, 60, 0.9, 0.3}, {3, 2, 57, 1.6, 0.6},
                                 {1, 3, 67, 2.3, 1.0}, {2, 0, 59, 3.0, 0.3}, {6, 0, 40, 3.7, 0.9},
                                 {3, 0, 55, 3.7, 0.35}};
    std::vector<PerformanceNote> perf;
    std::vector<DetectedNote> det;
    for (const N& p : plan) {
        PerformanceNote n;
        n.string = p.string, n.fret = p.fret, n.pitch = p.pitch, n.startS = p.t, n.durationS = 0.6, n.velocity = p.v;
        perf.push_back(n);
        DetectedNote d;
        d.onsetS = p.t, d.offsetS = p.t + 0.6, d.pitch = p.pitch;
        det.push_back(d);
    }
    const std::vector<float> audio = renderPerformance(perf, voice, 6, 5.0);
    estimateDynamics(det, audio, sr);
    for (const DetectedNote& d : det) {
        INFO("pitch " << d.pitch << " velocity " << d.velocity);
        CHECK(d.velocity > 0.0);
        CHECK(d.velocity <= 1.0);
    }
    // Loud notes come out loud, soft notes soft (the synth's own dynamics are
    // compressed, so only the order and a clear gap are checked).
    CHECK(det[0].velocity > 0.75);
    CHECK(det[3].velocity > 0.75);
    CHECK(det[1].velocity < det[2].velocity);
    CHECK(det[2].velocity < det[0].velocity);
    CHECK(det[1].velocity < det[0].velocity - 0.2);
    CHECK(det[4].velocity < det[3].velocity - 0.2);
    CHECK(det[6].velocity < det[5].velocity);  // the soft inner voice under a loud bass
}
