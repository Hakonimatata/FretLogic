#include "playback/voices.h"

#include <algorithm>
#include <cmath>

#include "playback/envelope_shape.h"
#include "playback/karplus.h"

namespace fl {

namespace {

// Scales another voice's output and shapes every note with the amplitude envelope
// (envelope_shape.h: applyAmpEnvelope).
class LevelledVoice : public GuitarVoice {
public:
    LevelledVoice(std::unique_ptr<GuitarVoice> inner, double gain, const ToneSettings& tone)
        : inner_(std::move(inner)), gain_(gain), tone_(tone) {}
    int sampleRate() const override { return inner_->sampleRate(); }
    std::string name() const override { return inner_->name(); }
    std::vector<float> renderNote(const PerformanceNote& note, int stringCount) const override {
        std::vector<float> out = inner_->renderNote(note, stringCount);
        if (gain_ != 1.0)
            for (float& v : out) v = static_cast<float>(v * gain_);
        applyAmpEnvelope(out, inner_->sampleRate(), note.durationS, tone_);
        return out;
    }

private:
    std::unique_ptr<GuitarVoice> inner_;
    double gain_;
    ToneSettings tone_;
};

struct Biquad {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    void process(std::vector<double>& x) const {
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        for (double& v : x) {
            const double y = b0 * v + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
            x2 = x1;
            x1 = v;
            y2 = y1;
            y1 = y;
            v = y;
        }
    }
};

constexpr double kPi = 3.14159265358979323846;

// K-weighting (ITU-R BS.1770): a high shelf of +4 dB above ~1.7 kHz and a 38 Hz high-pass.
std::vector<double> kWeighted(const std::vector<float>& in, double sr) {
    std::vector<double> x(in.begin(), in.end());
    {
        const double A = std::pow(10.0, 4.0 / 40.0), w = 2 * kPi * 1681.0 / sr, c = std::cos(w);
        const double alpha = std::sin(w) / 2.0 * std::sqrt(2.0), sa = 2 * std::sqrt(A) * alpha;
        const double a0 = (A + 1) - (A - 1) * c + sa;
        Biquad shelf;
        shelf.b0 = A * ((A + 1) + (A - 1) * c + sa) / a0;
        shelf.b1 = -2 * A * ((A - 1) + (A + 1) * c) / a0;
        shelf.b2 = A * ((A + 1) + (A - 1) * c - sa) / a0;
        shelf.a1 = 2 * ((A - 1) - (A + 1) * c) / a0;
        shelf.a2 = ((A + 1) - (A - 1) * c - sa) / a0;
        shelf.process(x);
    }
    {
        const double w = 2 * kPi * 38.0 / sr, c = std::cos(w), alpha = std::sin(w) / (2 * 0.5);
        const double a0 = 1 + alpha;
        Biquad hp;
        hp.b0 = (1 + c) / 2 / a0;
        hp.b1 = -(1 + c) / a0;
        hp.b2 = (1 + c) / 2 / a0;
        hp.a1 = -2 * c / a0;
        hp.a2 = (1 - alpha) / a0;
        hp.process(x);
    }
    return x;
}

}  // namespace

std::vector<VoiceEntry> voiceCatalog(bool withSampled, bool withIchiyanagi) {
    // levelDb: measured with voiceLoudnessDb() so every voice reads about -22 dB on the
    // reference phrase at default tone (re-measure when a voice changes).
    std::vector<VoiceEntry> out;
    if (withSampled) {
        // General MIDI programs (0-based): 24 nylon, 25 steel, 26 jazz, 27 clean electric.
        out.push_back({"Acoustic steel (sampled)", -1, 0, 25, -1.6});
        out.push_back({"12-string acoustic (sampled)", -1, 8, 25, 0.9});  // GS variation bank 8
        out.push_back({"Classical nylon (sampled)", -1, 0, 24, -4.1});
    }
    if (withIchiyanagi) {
        // A real classical guitar (one player, one microphone): bank 0 its natural tone,
        // bank 8 the brighter "Cl.Guitar2" edit.
        out.push_back({"Classical nylon (Ichiyanagi)", -1, 0, 24, -8.1, kIchiyanagiFont});
        out.push_back({"Classical nylon, bright (Ichiyanagi)", -1, 8, 24, -8.0, kIchiyanagiFont});
    }
    if (withSampled) {
        out.push_back({"Clean electric (sampled)", -1, 0, 27, -3.4});
        out.push_back({"Jazz electric (sampled)", -1, 0, 26, -5.0});
    }
    static const double builtinLevelDb[] = {2.3, 2.8, 2.8, 2.3};
    const auto& profiles = guitarProfiles();
    for (size_t i = 0; i < profiles.size(); ++i)
        out.push_back({profiles[i].name + (withSampled ? " (synth)" : ""), static_cast<int>(i), 0, -1,
                       i < std::size(builtinLevelDb) ? builtinLevelDb[i] : 0.0});
    return out;
}

std::unique_ptr<GuitarVoice> makeVoice(const VoiceEntry& entry, const std::shared_ptr<const SoundFont>& font,
                                       int sampleRate, const ToneSettings& tone, unsigned seed) {
    std::unique_ptr<GuitarVoice> voice;
    if (!entry.sampled()) {
        const auto& profiles = guitarProfiles();
        const size_t i = std::min(static_cast<size_t>(entry.builtin), profiles.size() - 1);
        voice = std::make_unique<KarplusStrongGuitar>(profiles[i], sampleRate, seed, tone);
    } else {
        if (!font) return nullptr;
        const SfPreset* preset = font->preset(entry.bank, entry.program);
        if (!preset || preset->zones.empty()) return nullptr;
        voice = std::make_unique<SampledGuitar>(font, preset, entry.name, sampleRate, seed, tone);
    }
    if (entry.levelDb == 0.0 && !tone.envelopeActive()) return voice;
    return std::make_unique<LevelledVoice>(std::move(voice), std::pow(10.0, entry.levelDb / 20.0), tone);
}

std::vector<PerformanceNote> loudnessReferencePhrase() {
    // Standard tuning, string 1 = high E. Open strings sound E4 B3 G3 D3 A2 E2.
    static const int open[7] = {0, 64, 59, 55, 50, 45, 40};
    std::vector<PerformanceNote> out;
    double t = 0.0;
    auto note = [&](int string, int fret, double start, double dur) {
        PerformanceNote n;
        n.string = string;
        n.fret = fret;
        n.pitch = open[string] + fret;
        n.startS = start;
        n.durationS = dur;
        n.velocity = 0.8;
        out.push_back(n);
    };
    // Single notes across the neck: every string, low, middle and high frets.
    for (int fret : {0, 5, 12})
        for (int string = 6; string >= 1; --string) {
            note(string, fret, t, 0.45);
            t += 0.5;
        }
    // Two strummed chords (open C, barre G at the 3rd fret).
    const int c[7] = {0, 0, 1, 0, 2, 3, -1}, g[7] = {0, 3, 3, 4, 5, 5, 3};
    for (const int* shape : {c, g, c, g}) {
        int k = 0;
        for (int string = 6; string >= 1; --string)
            if (shape[string] >= 0) note(string, shape[string], t + 0.012 * k++, 1.4);
        t += 1.5;
    }
    return out;
}

double voiceLoudnessDb(const GuitarVoice& voice) {
    const std::vector<PerformanceNote> phrase = loudnessReferencePhrase();
    const std::vector<float> audio = renderPerformance(phrase, voice, 6);
    const double sr = voice.sampleRate();
    const std::vector<double> x = kWeighted(audio, sr);
    // 400 ms blocks with 75 % overlap; absolute gate at -70 dB, relative gate at -10 dB.
    const size_t block = static_cast<size_t>(0.4 * sr), step = block / 4;
    std::vector<double> ms;
    for (size_t a = 0; a + block <= x.size(); a += step) {
        double e = 0;
        for (size_t i = a; i < a + block; ++i) e += x[i] * x[i];
        ms.push_back(e / static_cast<double>(block));
    }
    auto gatedMean = [&](double gate) {
        double sum = 0;
        size_t n = 0;
        for (double v : ms)
            if (v > gate) {
                sum += v;
                ++n;
            }
        return n ? sum / static_cast<double>(n) : 0.0;
    };
    const double abs = gatedMean(1e-7);
    if (abs <= 0) return -120.0;
    const double rel = gatedMean(abs * 0.1);
    return 10.0 * std::log10(std::max(rel, 1e-12));
}

}  // namespace fl
