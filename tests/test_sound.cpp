// Organic tab playback: the SoundFont reader, the sampled guitar and humanize().
#include <catch_amalgamated.hpp>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <map>

#include "core/pitch.h"
#include "playback/humanize.h"
#include "playback/karplus.h"
#include "playback/soundfont.h"
#include "playback/voices.h"

using namespace fl;
using Catch::Approx;

namespace {

constexpr double kPi = 3.141592653589793;

// Zero-crossing rate over [from, from + len) -> frequency of a near-sinusoid.
double crossingHz(const std::vector<float>& x, int sr, size_t from, size_t len) {
    double first = -1, last = -1;
    int n = 0;
    for (size_t i = from + 1; i < from + len && i < x.size(); ++i)
        if (x[i - 1] < 0.f && x[i] >= 0.f) {
            const double t = static_cast<double>(i - 1) + x[i - 1] / (x[i - 1] - x[i]);
            if (first < 0) first = t;
            last = t;
            ++n;
        }
    return n > 1 ? sr * (n - 1) / (last - first) : 0.0;
}

double peakAbs(const std::vector<float>& x, size_t from, size_t to) {
    double p = 0;
    for (size_t i = from; i < std::min(to, x.size()); ++i) p = std::max(p, static_cast<double>(std::abs(x[i])));
    return p;
}

// --- a tiny SoundFont writer: one looped sine sample, one instrument, one preset.
void put16(std::vector<uint8_t>& b, int v) {
    b.push_back(static_cast<uint8_t>(v & 0xff));
    b.push_back(static_cast<uint8_t>((v >> 8) & 0xff));
}
void put32(std::vector<uint8_t>& b, uint32_t v) {
    for (int i = 0; i < 4; ++i) b.push_back(static_cast<uint8_t>((v >> (8 * i)) & 0xff));
}
void putId(std::vector<uint8_t>& b, const char* id) { b.insert(b.end(), id, id + 4); }
void putName(std::vector<uint8_t>& b, const char* name) {
    char buf[20] = {};
    std::strncpy(buf, name, 19);
    b.insert(b.end(), buf, buf + 20);
}
std::vector<uint8_t> chunk(const char* id, const std::vector<uint8_t>& body) {
    std::vector<uint8_t> b;
    putId(b, id);
    put32(b, static_cast<uint32_t>(body.size()));
    b.insert(b.end(), body.begin(), body.end());
    if (body.size() & 1) b.push_back(0);
    return b;
}
std::vector<uint8_t> list(const char* type, const std::vector<std::vector<uint8_t>>& parts) {
    std::vector<uint8_t> body;
    putId(body, type);
    for (const auto& p : parts) body.insert(body.end(), p.begin(), p.end());
    return chunk("LIST", body);
}

// A4 sine (440 Hz at 44.1 kHz), 0.5 s, looped over whole periods; decays 20 dB / s.
std::vector<uint8_t> sineFont(int program) {
    const int sr = 44100, len = 22050;
    std::vector<uint8_t> smpl;
    for (int i = 0; i < len + 46; ++i)  // + 46 zero samples, as the spec asks
        put16(smpl, i < len ? static_cast<int>(std::lround(16000 * std::sin(2 * kPi * 440.0 * i / sr))) : 0);
    const uint32_t loopStart = 4410, loopEnd = loopStart + 4 * 2205;  // 2205 samples = 22 whole periods
    std::vector<uint8_t> shdr;
    putName(shdr, "sine");
    put32(shdr, 0);
    put32(shdr, len);
    put32(shdr, loopStart);
    put32(shdr, loopEnd);
    put32(shdr, sr);
    shdr.push_back(69);
    shdr.push_back(0);
    put16(shdr, 0);
    put16(shdr, 1);
    putName(shdr, "EOS");
    for (int i = 0; i < 26; ++i) shdr.push_back(0);
    // Instrument: one zone (sampleModes 1, decay 5 s to -100 dB, release 0.1 s, sample 0).
    std::vector<uint8_t> igen, ibag, inst;
    auto gen = [](std::vector<uint8_t>& b, int oper, int amount) {
        put16(b, oper);
        put16(b, amount);
    };
    put16(ibag, 0);
    put16(ibag, 0);
    gen(igen, 54, 1);
    gen(igen, 36, static_cast<int>(std::lround(1200 * std::log2(5.0))));
    gen(igen, 37, 1000);
    gen(igen, 38, static_cast<int>(std::lround(1200 * std::log2(0.1))));
    gen(igen, 53, 0);
    put16(ibag, 5);
    put16(ibag, 0);
    gen(igen, 0, 0);
    putName(inst, "sine inst");
    put16(inst, 0);
    putName(inst, "EOI");
    put16(inst, 1);
    // Preset: one zone pointing at instrument 0.
    std::vector<uint8_t> pgen, pbag, phdr;
    put16(pbag, 0);
    put16(pbag, 0);
    gen(pgen, 41, 0);
    put16(pbag, 1);
    put16(pbag, 0);
    gen(pgen, 0, 0);
    putName(phdr, "Sine Guitar");
    put16(phdr, program);
    put16(phdr, 0);
    put16(phdr, 0);
    put32(phdr, 0);
    put32(phdr, 0);
    put32(phdr, 0);
    putName(phdr, "EOP");
    put16(phdr, 0);
    put16(phdr, 0);
    put16(phdr, 1);
    put32(phdr, 0);
    put32(phdr, 0);
    put32(phdr, 0);
    std::vector<uint8_t> mod(10, 0);
    const auto body = list("pdta", {chunk("phdr", phdr), chunk("pbag", pbag), chunk("pmod", mod), chunk("pgen", pgen),
                                    chunk("inst", inst), chunk("ibag", ibag), chunk("imod", mod), chunk("igen", igen),
                                    chunk("shdr", shdr)});
    std::vector<uint8_t> riff;
    putId(riff, "sfbk");
    const auto info = list("INFO", {chunk("ifil", {2, 0, 1, 0})});
    const auto sdta = list("sdta", {chunk("smpl", smpl)});
    riff.insert(riff.end(), info.begin(), info.end());
    riff.insert(riff.end(), sdta.begin(), sdta.end());
    riff.insert(riff.end(), body.begin(), body.end());
    return chunk("RIFF", riff);
}

ToneSettings exactTone() {
    ToneSettings t;
    t.variation = 0;
    t.detune = 0;
    t.strum = 0;
    t.timing = 0;
    t.tone = 1.0;  // keep the low-pass out of the way
    return t;
}

}  // namespace

TEST_CASE("the SoundFont reader finds presets, zones and samples") {
    const auto font = parseSoundFont(sineFont(25));
    REQUIRE(font->samples.size() == 1);
    CHECK(font->samples[0].originalPitch == 69);
    CHECK(font->samples[0].end == 22050);
    const SfPreset* p = font->preset(0, 25);
    REQUIRE(p);
    CHECK(p->name == "Sine Guitar");
    REQUIRE(p->zones.size() == 1);
    CHECK(p->zones[0].sampleModes == 1);
    CHECK(p->zones[0].sustainCb == 1000);
    CHECK(font->preset(0, 24) == nullptr);
    CHECK_THROWS(parseSoundFont(std::vector<uint8_t>(64, 0)));
}

TEST_CASE("the sampled guitar plays at the right pitch, loops, and releases") {
    const auto font = parseSoundFont(sineFont(25));
    auto voice = makeVoice(voiceCatalog(true).front(), font, 44100, exactTone());
    REQUIRE(voice);
    PerformanceNote n;
    n.pitch = 57;  // A3: the A4 sample an octave down
    n.durationS = 2.0;
    n.velocity = 0.8;
    const auto y = voice->renderNote(n, 6);
    REQUIRE(y.size() > static_cast<size_t>(2.0 * 44100));
    CHECK(crossingHz(y, 44100, 4410, 22050) == Approx(220.0).epsilon(0.003));
    // Past the sample's end (0.5 s at A4 = 1 s at A3) the loop keeps it sounding, decaying
    // 20 dB/s as the zone's envelope says (1.4 s later: -28 dB).
    const double early = peakAbs(y, static_cast<size_t>(0.1 * 44100), static_cast<size_t>(0.2 * 44100));
    const double late = peakAbs(y, static_cast<size_t>(1.5 * 44100), static_cast<size_t>(1.6 * 44100));
    CHECK(20 * std::log10(late / early) == Approx(-28.0).margin(2.0));
    // Released at 2 s: silent soon after.
    CHECK(peakAbs(y, static_cast<size_t>(2.25 * 44100), y.size()) < 0.01);
    // Detune moves the pitch by the asked cents.
    n.detuneCents = 20;
    const auto z = voice->renderNote(n, 6);
    CHECK(crossingHz(z, 44100, 4410, 22050) == Approx(220.0 * std::pow(2.0, 20 / 1200.0)).epsilon(0.002));
}

TEST_CASE("a missing preset gives no voice (the caller falls back to the synth)") {
    const auto font = parseSoundFont(sineFont(99));
    CHECK_FALSE(makeVoice(voiceCatalog(true).front(), font, 44100, ToneSettings{}));
    CHECK_FALSE(makeVoice(voiceCatalog(true).front(), nullptr, 44100, ToneSettings{}));
    const auto synthOnly = voiceCatalog(false);
    REQUIRE(synthOnly.size() == guitarProfiles().size());
    CHECK(makeVoice(synthOnly.front(), nullptr, 44100, ToneSettings{}));
}

TEST_CASE("GeneralUser GS guitars are in tune (when the SoundFont is installed)") {
    const std::filesystem::path file = std::filesystem::path(FL_SOURCE_DIR) / "resources/soundfonts/GeneralUser-GS.sf2";
    if (!std::filesystem::exists(file)) SKIP("tools/fetch_soundfont.sh not run");
    const auto font = loadSoundFont(file);
    const Instrument g;
    for (const VoiceEntry& e : voiceCatalog(true)) {
        if (!e.sampled()) continue;
        auto voice = makeVoice(e, font, 44100, exactTone());
        REQUIRE(voice);
        for (int s : {6, 3, 1}) {
            PerformanceNote n;
            n.string = s;
            n.fret = 5;
            n.pitch = g.pitchAt({s, 5});
            n.durationS = 1.5;
            const auto y = voice->renderNote(n, 6);
            REQUIRE(y.size() > 44100);
            // Autocorrelation peak near the expected period.
            const double hz = midiToHz(n.pitch);
            const int lo = static_cast<int>(44100 / (hz * 1.06)), hi = static_cast<int>(44100 / (hz / 1.06)) + 1;
            double best = -1e30;
            int lag = lo;
            for (int L = lo; L <= hi; ++L) {
                double v = 0;
                for (size_t i = 8000; i < 8000 + 8192; ++i) v += y[i] * y[i + static_cast<size_t>(L)];
                if (v > best) best = v, lag = L;
            }
            const double cents = 1200 * std::log2((44100.0 / lag) / hz);
            INFO(e.name << " string " << s << " lag " << lag);
            CHECK(std::abs(cents) < 40.0);  // integer-lag resolution at these pitches
            CHECK(peakAbs(y, 0, y.size()) > 0.02);
            CHECK(peakAbs(y, 0, y.size()) < 1.5);
        }
    }
}

TEST_CASE("humanize: strummed chords, pinches, timing and string detune") {
    std::vector<PerformanceNote> chord;
    for (int s = 1; s <= 6; ++s) {
        PerformanceNote n;
        n.string = s;
        n.fret = 2;
        n.pitch = 40 + 5 * (6 - s);
        n.startS = 1.0;
        n.durationS = 1.0;
        n.velocity = 0.7;
        chord.push_back(n);
    }
    SECTION("all off: unchanged") {
        ToneSettings t;
        t.detune = t.strum = t.timing = 0;
        const auto out = humanize(chord, t);
        for (const auto& n : out) {
            CHECK(n.startS == 1.0);
            CHECK(n.detuneCents == 0.0);
        }
    }
    SECTION("a downstroke: low strings first, spread over tens of ms") {
        ToneSettings t;
        t.timing = 0;
        const auto out = humanize(chord, t);
        std::map<int, double> start;
        for (const auto& n : out) start[n.string] = n.startS;
        for (int s = 1; s < 6; ++s) CHECK(start[s] > start[s + 1]);
        const double spread = start[1] - start[6];
        CHECK(spread > 0.015);
        CHECK(spread < 0.08);
        for (const auto& n : out) CHECK(n.startS + n.durationS == Approx(2.0));  // ends stay
    }
    SECTION("quick successive strums alternate down and up") {
        std::vector<PerformanceNote> two = chord;
        for (auto n : chord) {
            n.startS = 1.3;
            two.push_back(n);
        }
        ToneSettings t;
        t.timing = 0;
        const auto out = humanize(two, t);
        std::map<int, double> first, second;
        for (const auto& n : out) (n.startS < 1.15 ? first : second)[n.string] = n.startS;
        REQUIRE(second.size() == 6);
        CHECK(first[6] < first[1]);    // down
        CHECK(second[1] < second[6]);  // up
    }
    SECTION("a pinch stays together; timing moves notes a few ms") {
        std::vector<PerformanceNote> pinch(chord.begin(), chord.begin() + 2);
        ToneSettings t;
        const auto out = humanize(pinch, t);
        CHECK(std::abs(out[0].startS - out[1].startS) < 0.004);
        CHECK(std::abs(out[0].startS - 1.0) < 0.02);
    }
    SECTION("string detune is fixed per string and small") {
        CHECK(stringDetuneCents(3, 0, 0.4) == stringDetuneCents(3, 0, 0.4));
        CHECK(stringDetuneCents(3, 12, 0.4) > stringDetuneCents(3, 0, 0.4));  // fret stretch
        for (int s = 1; s <= 6; ++s) CHECK(std::abs(stringDetuneCents(s, 0, 0.4)) <= 2.4 + 1e-9);
        CHECK(stringDetuneCents(2, 5, 0.0) == 0.0);
    }
}

TEST_CASE("pitch glide: a pluck starts sharp and settles") {
    const PitchCurve c = pitchCurveFor(0.8, 0.5, 11);
    CHECK(c.at(0.0) > 3.0);
    CHECK(std::abs(c.at(0.4)) < 2.0);
    std::vector<double> x(44100);
    for (size_t i = 0; i < x.size(); ++i) x[i] = std::sin(2 * kPi * 220.0 * static_cast<double>(i) / 44100);
    applyPitchCurve(x, 44100, c);
    std::vector<float> f(x.begin(), x.end());
    const double early = crossingHz(f, 44100, 0, 2205), late = crossingHz(f, 44100, 30000, 8820);
    CHECK(early > late);
    CHECK(1200 * std::log2(late / 220.0) == Approx(0.0).margin(2.5));
}

TEST_CASE("every guitar voice plays at about the same loudness") {
    const std::filesystem::path file = std::filesystem::path(FL_SOURCE_DIR) / "resources/soundfonts/GeneralUser-GS.sf2";
    std::shared_ptr<const fl::SoundFont> font;
    if (std::filesystem::exists(file)) font = fl::loadSoundFont(file.string());
    double lo = 1e9, hi = -1e9;
    for (const fl::VoiceEntry& e : fl::voiceCatalog(font != nullptr)) {
        auto voice = fl::makeVoice(e, font, 44100, fl::ToneSettings{});
        REQUIRE(voice);
        const double db = fl::voiceLoudnessDb(*voice);
        UNSCOPED_INFO(e.name << ": " << db << " dB (level " << e.levelDb << " dB)");
        lo = std::min(lo, db);
        hi = std::max(hi, db);
    }
    CHECK(hi - lo < 1.0);
}
