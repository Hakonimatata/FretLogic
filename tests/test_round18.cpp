// Round 18 (Description.md "Runde 18", with the envelope left from "Runde 17"): numbered
// flags, the delay's stereo modes, the Serum-style amplitude envelope, the sound settings as
// key -> value (application settings and presets) and the user's sound presets as JSON.
#include <catch_amalgamated.hpp>
#include <cmath>
#include <set>

#include "app/editing.h"
#include "app/flags.h"
#include "playback/effects.h"
#include "playback/envelope_shape.h"
#include "playback/voices.h"
#include "project/project_file.h"
#include "project/sound_presets.h"
#include "export/video_export.h"
#include <QImage>
#include <filesystem>

using namespace fl;
using Catch::Approx;

namespace {
constexpr int kSr = 44100;

std::vector<float> click() {  // one sample, then silence
    std::vector<float> x(kSr / 2, 0.f);
    x[0] = 1.f;
    return x;
}

// Index of the loudest sample in a channel after `from`.
size_t loudestAfter(const std::vector<float>& stereo, int ch, size_t from) {
    size_t best = from;
    float m = 0.f;
    for (size_t i = from; 2 * i + ch < stereo.size(); ++i)
        if (std::abs(stereo[2 * i + ch]) > m) {
            m = std::abs(stereo[2 * i + ch]);
            best = i;
        }
    return best;
}
}  // namespace

// ------------------------------------------------------------------ flags

TEST_CASE("flags: 1 is bar 1, new flags take the lowest free number and keep it") {
    Project p;
    p.tempoMap = TempoMap::constant(120, 60, 1.5);  // bar 1 at 1.5 s
    REQUIRE(flagTime(p, 1) == Approx(1.5));
    CHECK_FALSE(flagTime(p, 2).has_value());
    CHECK(addFlag(p, 10.0) == 2);
    CHECK(addFlag(p, 5.0) == 3);
    CHECK(addFlag(p, 20.0, "Solo") == 4);
    CHECK(addFlag(p, 10.004) == 2);  // the same place: no second flag
    REQUIRE(removeFlag(p, 3));
    CHECK(addFlag(p, 30.0) == 3);  // the freed number comes back
    CHECK(*flagTime(p, 2) == Approx(10.0));
    REQUIRE(moveFlag(p, 2, 12.0));
    CHECK(*flagTime(p, 2) == Approx(12.0));
    CHECK_FALSE(moveFlag(p, 9, 1.0));
    REQUIRE(renameFlag(p, 2, "Chorus"));
    CHECK(findFlag(p, 2)->name == "Chorus");
    // allFlags: bar 1 included, in time order.
    const std::vector<Flag> all = allFlags(p);
    REQUIRE(all.size() == 4);
    CHECK(all[0].number == 1);
    CHECK(all[1].number == 2);
    CHECK(all[2].number == 4);
    CHECK(all[3].number == 3);
    // Moving bar 1 moves flag 1, the others stay.
    setDownbeat(p, 2.0, 60);
    CHECK(*flagTime(p, 1) == Approx(2.0));
    CHECK(*flagTime(p, 2) == Approx(12.0));
}

TEST_CASE("flags: every number taken is refused; flags survive save and load") {
    Project p;
    p.tempoMap = TempoMap::constant(100, 200);
    for (int i = 2; i <= kMaxFlag; ++i) REQUIRE(addFlag(p, static_cast<double>(i)) == i);
    CHECK(nextFlagNumber(p) == 0);
    CHECK_THROWS_AS(addFlag(p, 150.0), EditError);
    Project q;
    q.tempoMap = TempoMap::constant(100, 200);
    addFlag(q, 3.25, "Verse 2");
    addFlag(q, 7.5);
    const Project back = projectFromJson(projectToJson(q), kProjectFormatVersion);
    CHECK(back.flags == q.flags);
}

// ------------------------------------------------------------------ delay modes

TEST_CASE("delay: mono, ping-pong, stereo offset and tape place the echoes as named") {
    EffectSettings e;
    e.delay = true;
    e.delayMs = 100;
    e.delayFeedback = 0.5;
    e.delayMix = 1.0;
    e.delayTone = 1.0;  // bright: the echo stays a sharp click
    const size_t T = kSr / 10;
    std::vector<float> x = click();
    auto run = [&](int mode) {
        e.delayMode = mode;
        return applyEffects(x, kSr, e, 120);
    };
    SECTION("mono: the first echo on both sides at once") {
        const auto out = run(0);
        CHECK(loudestAfter(out, 0, 10) == Approx(T).margin(3));
        CHECK(loudestAfter(out, 1, 10) == Approx(T).margin(3));
    }
    SECTION("ping-pong: left first, then right") {
        const auto out = run(1);
        CHECK(loudestAfter(out, 0, 10) == Approx(T).margin(3));
        CHECK(loudestAfter(out, 1, 10) == Approx(2 * T).margin(3));
    }
    SECTION("stereo offset: the right side a quarter later") {
        e.delayOffset = 0.25;
        const auto out = run(2);
        CHECK(loudestAfter(out, 0, 10) == Approx(T).margin(3));
        CHECK(loudestAfter(out, 1, 10) == Approx(T * 1.25).margin(3));
    }
    SECTION("tape: an echo near the time, darker on every repeat, finite") {
        const auto out = run(3);
        const size_t first = loudestAfter(out, 0, 10);
        CHECK(first == Approx(T).margin(T / 50));
        for (float v : out) REQUIRE(std::isfinite(v));
        // The second echo is smeared (filtered) more: lower peak than the first.
        const size_t second = loudestAfter(out, 0, first + T / 2);
        CHECK(std::abs(out[2 * second]) < std::abs(out[2 * first]));
    }
}

TEST_CASE("delay: the Tone knob darkens the repeats") {
    EffectSettings e;
    e.delay = true;
    e.delayMode = 0;
    e.delayMs = 50;
    e.delayFeedback = 0.6;
    e.delayMix = 1.0;
    // White-ish noise burst, then the tail is measured for its high-frequency share.
    std::vector<float> x(kSr / 4, 0.f);
    uint32_t seed = 1;
    for (size_t i = 0; i < 2000; ++i) {
        seed = seed * 1664525u + 1013904223u;
        x[i] = static_cast<float>((seed >> 8) / 8388608.0 - 1.0);
    }
    auto hfShare = [&](double tone) {
        e.delayTone = tone;
        const auto out = applyEffects(x, kSr, e, 120);
        double diff = 0, all = 0;  // first difference ~ the high frequencies
        for (size_t i = 4700; i + 1 < out.size() / 2; ++i) {  // after the first echo (it is not filtered)
            const double a = out[2 * i], b = out[2 * i + 2];
            diff += (b - a) * (b - a);
            all += a * a;
        }
        return diff / std::max(1e-12, all);
    };
    CHECK(hfShare(0.1) < 0.5 * hfShare(1.0));
}

// ------------------------------------------------------------------ envelope

TEST_CASE("envelope: the defaults change nothing; A, H, D and S shape the level") {
    ToneSettings t;
    CHECK_FALSE(t.envelopeActive());
    std::vector<float> x(kSr, 0.5f);
    const std::vector<float> same = x;
    applyAmpEnvelope(x, kSr, 0.8, t);
    CHECK(x == same);

    t.envAttackMs = 100;
    t.envHoldMs = 50;
    t.envDecayMs = 200;
    t.envSustain = 0.25;
    CHECK(t.envelopeActive());
    CHECK(ampEnvelopeGain(0.0, 1.0, t) == Approx(0.0));
    CHECK(ampEnvelopeGain(0.05, 1.0, t) == Approx(0.5));  // straight attack: halfway
    CHECK(ampEnvelopeGain(0.12, 1.0, t) == Approx(1.0));   // holding
    CHECK(ampEnvelopeGain(0.25, 1.0, t) == Approx(1.0 - 0.75 * 0.5));  // halfway down
    CHECK(ampEnvelopeGain(0.6, 1.0, t) == Approx(0.25));   // at the sustain level
    CHECK(ampEnvelopeGain(2.0, 0.12, t) == Approx(1.0));   // after note off: the level it had
    // Curves: a positive bend rises faster, a negative one slower.
    t.envAttackCurve = 0.8;
    CHECK(ampEnvelopeGain(0.05, 1.0, t) > 0.8);
    t.envAttackCurve = -0.8;
    CHECK(ampEnvelopeGain(0.05, 1.0, t) < 0.2);
    CHECK(envelopeBend(0.0, 0.5) == Approx(0.0));
    CHECK(envelopeBend(1.0, -0.5) == Approx(1.0));

    std::vector<float> y(kSr, 1.0f);
    t.envAttackCurve = 0;
    applyAmpEnvelope(y, kSr, 1.0, t);
    CHECK(y[0] == Approx(0.0).margin(1e-6));
    CHECK(y[kSr / 20] == Approx(0.5).margin(0.01));
    CHECK(y[kSr * 6 / 10] == Approx(0.25).margin(0.01));
}

TEST_CASE("envelope: a slow attack takes the pluck out of a rendered note") {
    ToneSettings soft;
    soft.envAttackMs = 400;
    const auto plain = makeVoice(VoiceEntry{"", 0}, nullptr, kSr, ToneSettings{});
    const auto swell = makeVoice(VoiceEntry{"", 0}, nullptr, kSr, soft);
    PerformanceNote n;
    n.string = 3;
    n.fret = 2;
    n.pitch = 57;
    n.durationS = 1.5;
    const std::vector<float> a = plain->renderNote(n, 6), b = swell->renderNote(n, 6);
    auto peak = [](const std::vector<float>& x, size_t from, size_t to) {
        float m = 0;
        for (size_t i = from; i < to && i < x.size(); ++i) m = std::max(m, std::abs(x[i]));
        return m;
    };
    const size_t ms50 = kSr / 20;
    CHECK(peak(b, 0, ms50) < 0.2f * peak(a, 0, ms50));               // the first 50 ms: nearly silent
    CHECK(peak(b, kSr / 2, kSr) == Approx(peak(a, kSr / 2, kSr)).epsilon(0.02));  // after the attack: the same
}

// ------------------------------------------------------------------ settings as values, presets

TEST_CASE("sound values: every setting round-trips, parts stay apart") {
    SoundSettings s;
    s.tone.tone = 0.3;
    s.tone.envAttackMs = 120;
    s.tone.envDecayCurve = -0.4;
    s.effects.delay = true;
    s.effects.delayMode = 2;
    s.effects.delayOffset = 0.4;
    s.effects.delaySync = 3;
    s.reverb.size = 0.9;
    SoundSettings back;
    setSoundValues(back, soundValues(s));
    CHECK(back == s);
    // Only the effects.
    SoundSettings fx;
    setSoundValues(fx, soundValues(s, kSoundEffects), kSoundAll);
    CHECK(fx.effects == s.effects);
    CHECK(fx.tone == ToneSettings{});
    CHECK(fx.reverb == ReverbSettings{});
    // Keys are unique (they are the application settings' names).
    std::set<std::string> keys;
    for (const SoundField& f : soundFields()) CHECK(keys.insert(f.key).second);
}

TEST_CASE("presets: a whole sound and an effect chain as JSON") {
    UserPreset p;
    p.name = "Ambient";
    p.voice = "Classical nylon (sampled)";
    p.settings.tone.body = 0.8;
    p.settings.tone.envSustain = 0.5;
    p.settings.effects.chorus = true;
    p.settings.effects.delayMode = 3;
    p.settings.reverb.mix = 0.4;
    const QString sound = presetToJson(p, PresetKind::Sound);
    SoundSettings base;
    base.profile = 2;
    base.tone.body = 0.1;
    const auto back = presetFromJson("Ambient", sound, PresetKind::Sound, base);
    REQUIRE(back);
    CHECK(back->voice == p.voice);
    CHECK(back->settings.tone == p.settings.tone);
    CHECK(back->settings.effects == p.settings.effects);
    CHECK(back->settings.reverb == p.settings.reverb);
    CHECK(back->settings.profile == 2);  // the caller sets the guitar from the name
    // An effect chain changes only the effects.
    const QString chain = presetToJson(p, PresetKind::Effects);
    const auto fx = presetFromJson("Chain", chain, PresetKind::Effects, base);
    REQUIRE(fx);
    CHECK(fx->settings.effects == p.settings.effects);
    CHECK(fx->settings.tone == base.tone);
    CHECK(fx->voice.isEmpty());
    // Damaged or empty JSON is refused; unknown keys are ignored.
    CHECK_FALSE(presetFromJson("x", "not json", PresetKind::Sound, base));
    CHECK_FALSE(presetFromJson("x", "{\"values\":{}}", PresetKind::Sound, base));
    const auto odd = presetFromJson("x", "{\"values\":{\"body\":0.7,\"future/knob\":3}}", PresetKind::Sound, base);
    REQUIRE(odd);
    CHECK(odd->settings.tone.body == Approx(0.7));
}

// ------------------------------------------------------------------ video

namespace {
Project videoSong() {
    Project p;
    p.title = "Video test";
    p.tempoMap = TempoMap::constant(120, 30);
    for (int i = 0; i < 16; ++i) addNote(p, i * kPPQ, 1 + i % 3, (i * 2) % 7, kPPQ);
    return p;
}
}  // namespace

TEST_CASE("video: the playhead moves along, the sounding notes are lit, the lines scroll") {
    const Project p = videoSong();
    VideoOptions o;
    o.width = 960;
    o.height = 540;
    TabVideoRenderer r(p, o);
    const QImage a = r.frame(0.1);
    REQUIRE(a.size() == QSize(960, 540));
    const double x0 = r.playheadX();
    CHECK(r.litNotes() >= 1);
    QImage b;
    for (double t = 0.1; t < 1.2; t += 1.0 / 30) b = r.frame(t);
    CHECK(r.playheadX() > x0 + 20);  // a beat further on
    CHECK(r.litNotes() >= 1);
    // Between two notes there is nothing lit: past the end of the song.
    r.frame(20.0);
    CHECK(r.litNotes() == 0);
    // The frame is not blank: the tab is drawn (dark pixels) on the paper.
    int dark = 0;
    for (int y = 100; y < 400; y += 2)
        for (int x = 0; x < 960; x += 2)
            if (qGray(a.pixel(x, y)) < 80) ++dark;
    CHECK(dark > 200);
}

TEST_CASE("video: a short MP4 with sound is written (Windows' encoders)") {
    const Project p = videoSong();
    VideoAudio audio;
    audio.rate = 48000;
    audio.stereo.assign(2 * 48000 * 2, 0.f);
    for (size_t i = 0; i < audio.stereo.size() / 2; ++i)
        audio.stereo[2 * i] = audio.stereo[2 * i + 1] = static_cast<float>(0.2 * std::sin(2 * 3.14159265 * 440 * i / 48000.0));
    VideoOptions o;
    o.width = 640;
    o.height = 360;
    o.fps = 25;
    o.toS = 1.5;
    const auto file = std::filesystem::temp_directory_path() / "fl_test_video.mp4";
    std::filesystem::remove(file);
    double last = 0;
    try {
        exportVideo(p, audio, file, o, [&](double f) {
            last = f;
            return true;
        });
    } catch (const std::exception& e) {
        WARN("video export unavailable here: " << e.what());
        return;
    }
    REQUIRE(std::filesystem::exists(file));
    CHECK(std::filesystem::file_size(file) > 5000);
    CHECK(last == Approx(1.0));
    // A cancelled export leaves no file.
    const auto cancelled = std::filesystem::temp_directory_path() / "fl_test_video_cancel.mp4";
    CHECK_THROWS(exportVideo(p, audio, cancelled, o, [](double) { return false; }));
    CHECK_FALSE(std::filesystem::exists(cancelled));
    std::filesystem::remove(file);
}
