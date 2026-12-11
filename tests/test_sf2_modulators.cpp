// Round 17: SoundFont modulators and the modulation envelope on the filter. GeneralUser's
// steel guitars keep their filter at 495 Hz and open it with velocity through the
// modulation envelope; without that they sounded muffled.
#include <catch_amalgamated.hpp>
#include <cmath>
#include <complex>
#include <filesystem>

#include "playback/soundfont.h"
#include "playback/voices.h"

using namespace fl;
using Catch::Approx;

namespace {

constexpr double kPi = 3.141592653589793;

// Share of the energy above 3 kHz in the first `seconds` of x, in dB (DFT on log-spaced bins).
double highShareDb(const std::vector<float>& x, double sr, double seconds = 0.4) {
    const size_t n = 4096;
    double all = 0, high = 0;
    for (size_t off = 0; off + n <= std::min(x.size(), static_cast<size_t>(seconds * sr)); off += n / 2) {
        for (double f = 60.0; f < sr / 2; f *= 1.06) {
            std::complex<double> s = 0;
            for (size_t i = 0; i < n; ++i) {
                const double w = 0.5 - 0.5 * std::cos(2 * kPi * static_cast<double>(i) / n);
                s += w * static_cast<double>(x[off + i]) * std::polar(1.0, -2 * kPi * f * static_cast<double>(i) / sr);
            }
            const double p = std::norm(s) * f;  // per band, bands ~ f wide
            all += p;
            if (f > 3000) high += p;
        }
    }
    return 10 * std::log10(high / all + 1e-12);
}

std::vector<float> pluck(const GuitarVoice& v, int pitch) {
    PerformanceNote n;
    n.pitch = pitch;
    n.velocity = 0.7;
    n.durationS = 1.0;
    return v.renderNote(n, 6);
}

ToneSettings plain() {
    ToneSettings t;
    t.detune = 0;
    t.variation = 0;
    return t;
}

}  // namespace

TEST_CASE("SF2 modulators: sources, direction, polarity and curves") {
    SfModulator m;
    m.dest = 11;
    m.amount = 1000;
    m.src = 0x0002;  // velocity, positive, unipolar, linear
    CHECK(modulatorValue(m, 127, 60) == Approx(1000));
    CHECK(modulatorValue(m, 0, 60) == Approx(0));
    CHECK(modulatorValue(m, 64, 60) == Approx(1000 * 64 / 127.0));
    m.src = 0x0102;  // negative
    CHECK(modulatorValue(m, 127, 60) == Approx(0));
    CHECK(modulatorValue(m, 0, 60) == Approx(1000));
    m.src = 0x0203;  // key number, bipolar: -1 ... 1
    CHECK(modulatorValue(m, 100, 0) == Approx(-1000));
    CHECK(modulatorValue(m, 100, 127) == Approx(1000));
    m.src = 0x0402;  // concave: slow start, full at the top
    CHECK(modulatorValue(m, 64, 60) < 200);
    CHECK(modulatorValue(m, 127, 60) == Approx(1000));
    m.src = 0x0802;  // convex: fast start
    CHECK(modulatorValue(m, 64, 60) > 800);
    m.src = 0x0c02;  // switch
    CHECK(modulatorValue(m, 63, 60) == Approx(0));
    CHECK(modulatorValue(m, 64, 60) == Approx(1000));
    m.src = 0x0002;
    m.amountSrc = 0x0102;  // scaled by a negative velocity: zero at the top
    CHECK(modulatorValue(m, 127, 60) == Approx(0));
    m.amountSrc = 0;
    m.src = 0x0000;  // no controller: does nothing
    CHECK(modulatorValue(m, 127, 60) == Approx(0));
    m.src = 0x0087;  // CC7 (volume) at its default of 100
    CHECK(modulatorValue(m, 127, 60) == Approx(1000 * 100 / 127.0));
}

TEST_CASE("SF2 filter: the modulation envelope sweeps the cut-off down to its sustain") {
    SfZone z;
    z.filterFcCents = 7000;
    z.modEnvToFilterFc = 900;
    z.modDecayTc = 0;      // 1 s, full scale
    z.modSustain = 800;    // 20 % of the peak
    z.modulators.push_back({0x0002, 11, 0, 0, 4000});  // velocity opens the sweep further
    const SfZone::Filter f = z.filterFor(127, 60);
    REQUIRE(f.moves());
    CHECK(f.at(0.0) == Approx(7000 + 4900));
    CHECK(f.at(0.5) == Approx(7000 + 0.5 * 4900));
    CHECK(f.at(5.0) == Approx(7000 + 0.2 * 4900));
    const SfZone::Filter soft = z.filterFor(1, 60);
    CHECK(soft.at(0.0) < f.at(0.0) - 3000);
    SfZone still;  // no filter at all
    CHECK_FALSE(still.filterFor(100, 60).moves());
    CHECK(still.filterFor(100, 60).at(0.3) == Approx(13500));
}

TEST_CASE("GeneralUser steel guitars are bright, not muffled (when the SoundFont is installed)") {
    const std::filesystem::path file = std::filesystem::path(FL_SOURCE_DIR) / "resources/soundfonts/GeneralUser-GS.sf2";
    if (!std::filesystem::exists(file)) SKIP("tools/fetch_soundfont.sh not run");
    const auto font = loadSoundFont(file);
    const SfPreset* steel = font->preset(0, 25);
    const SfPreset* twelve = font->preset(8, 25);
    const SfPreset* nylon = font->preset(0, 24);
    REQUIRE(steel);
    REQUIRE(twelve);
    REQUIRE(nylon);
    // The steel zones sit at 495 Hz without their modulators.
    for (const SfZone& z : steel->zones) CHECK(8.176 * std::pow(2.0, z.filterFcCents / 1200.0) < 600);
    const SampledGuitar s(font, steel, "steel", 44100, 7, plain());
    const SampledGuitar t(font, twelve, "12", 44100, 7, plain());
    const SampledGuitar n(font, nylon, "nylon", 44100, 7, plain());
    // The same zones with their filter stuck at the static cut-off (the old reading).
    SfPreset stuck = *steel;
    for (SfZone& z : stuck.zones) {
        z.modEnvToFilterFc = 0;
        z.modulators.clear();
    }
    const SampledGuitar old(font, &stuck, "steel", 44100, 7, plain());
    for (int pitch : {52, 64, 71}) {
        const double hs = highShareDb(pluck(s, pitch), 44100), ho = highShareDb(pluck(old, pitch), 44100),
                     ht = highShareDb(pluck(t, pitch), 44100), hn = highShareDb(pluck(n, pitch), 44100);
        INFO("pitch " << pitch << ": steel " << hs << " dB (stuck filter " << ho << " dB), 12-string " << ht
                      << " dB, nylon " << hn << " dB");
        CHECK(hs > ho + 15.0);
        CHECK(ht > hn - 6.0);  // the 12-string about as bright as the nylon guitar, or brighter
    }
    // The bright attack darkens as the note rings (the sweep), as the bank intends.
    const auto y = pluck(s, 64);
    std::vector<float> late(y.begin() + 44100 * 6 / 10, y.end());
    CHECK(highShareDb(late, 44100, 0.3) < highShareDb(y, 44100, 0.2));
}

TEST_CASE("a dark layer no longer darkens the other zones of a note (Ichiyanagi low strings)") {
    const std::filesystem::path file = std::filesystem::path(FL_SOURCE_DIR) / "resources/soundfonts" / kIchiyanagiFont;
    if (!std::filesystem::exists(file)) SKIP("tools/fetch_soundfont_ichiyanagi.sh not run");
    const auto font = loadSoundFont(file);
    const SfPreset* p = font->preset(0, 24);
    REQUIRE(p);
    int layers = 0;
    for (const SfZone& z : p->zones)
        if (40 >= z.keyLo && 40 <= z.keyHi) ++layers;
    REQUIRE(layers == 2);  // the string sample and a knock filtered at 1 kHz
    // The string zone alone, without the knock.
    SfPreset alone = *p;
    std::erase_if(alone.zones, [](const SfZone& z) {
        return 40 >= z.keyLo && 40 <= z.keyHi && 8.176 * std::pow(2.0, z.filterFcCents / 1200.0) < 2000;
    });
    REQUIRE(alone.zones.size() == p->zones.size() - 1);
    const SampledGuitar g(font, p, "ichi", 44100, 7, plain()), a(font, &alone, "ichi", 44100, 7, plain());
    const double both = highShareDb(pluck(g, 40), 44100), string = highShareDb(pluck(a, 40), 44100);
    INFO("E2 above 3 kHz: with the knock " << both << " dB, string alone " << string << " dB");
    CHECK(both > string - 6.0);  // a 1 kHz low-pass on the whole note took about 25 dB
}
