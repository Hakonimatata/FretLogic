#include "playback/soundfont.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <optional>
#include <random>
#include <stdexcept>

#include "core/pitch.h"
#include "playback/envelope_shape.h"
#include "playback/humanize.h"

namespace fl {

namespace {

constexpr double kPi = 3.14159265358979323846;

// ------------------------------------------------------------------ RIFF reading

struct Reader {
    const uint8_t* p;
    size_t n;
    uint16_t u16(size_t at) const { return static_cast<uint16_t>(p[at] | (p[at + 1] << 8)); }
    int16_t s16(size_t at) const { return static_cast<int16_t>(u16(at)); }
    uint32_t u32(size_t at) const {
        return static_cast<uint32_t>(p[at]) | (static_cast<uint32_t>(p[at + 1]) << 8) |
               (static_cast<uint32_t>(p[at + 2]) << 16) | (static_cast<uint32_t>(p[at + 3]) << 24);
    }
    std::string id(size_t at) const { return std::string(reinterpret_cast<const char*>(p + at), 4); }
    std::string name(size_t at) const {
        const char* c = reinterpret_cast<const char*>(p + at);
        return std::string(c, strnlen(c, 20));
    }
};

struct Chunk {
    size_t at = 0, size = 0;
};

// Sub-chunks of a LIST body [from, to).
std::map<std::string, Chunk> chunks(const Reader& r, size_t from, size_t to) {
    std::map<std::string, Chunk> out;
    size_t i = from;
    while (i + 8 <= to) {
        const std::string id = r.id(i);
        const size_t size = r.u32(i + 4);
        if (i + 8 + size > to) throw std::runtime_error("SoundFont: truncated chunk " + id);
        if (id == "LIST") out[r.id(i + 8)] = {i + 12, size - 4};
        else out[id] = {i + 8, size};
        i += 8 + size + (size & 1);
    }
    return out;
}

// ------------------------------------------------------------------ generators

enum Gen : int {
    StartAddrs = 0, EndAddrs = 1, StartLoopAddrs = 2, EndLoopAddrs = 3, StartAddrsCoarse = 4,
    FilterFc = 8, FilterQ = 9, ModEnvToFilterFc = 11, EndAddrsCoarse = 12, Pan = 17, DelayModEnv = 25,
    AttackModEnv = 26, HoldModEnv = 27, DecayModEnv = 28, SustainModEnv = 29, ReleaseModEnv = 30,
    KeyToModHold = 31, KeyToModDecay = 32, DelayVolEnv = 33, AttackVolEnv = 34,
    HoldVolEnv = 35, DecayVolEnv = 36, SustainVolEnv = 37, ReleaseVolEnv = 38, KeyToHold = 39, KeyToDecay = 40,
    InstrumentGen = 41, KeyRange = 43, VelRange = 44, StartLoopAddrsCoarse = 45, Attenuation = 48,
    EndLoopAddrsCoarse = 50, CoarseTune = 51, FineTune = 52, SampleId = 53, SampleModes = 54, ScaleTuning = 56,
    RootKey = 58, GenCount = 61
};

struct GenSet {
    std::optional<int16_t> v[GenCount];
    int lo(int g) const { return v[g] ? (static_cast<uint16_t>(*v[g]) & 0xff) : 0; }
    int hi(int g) const { return v[g] ? (static_cast<uint16_t>(*v[g]) >> 8) : 127; }
};

struct Bag {
    GenSet gens;
    std::vector<SfModulator> mods;
};

// Zones (bags) of a preset or instrument: [bagFrom, bagTo) of the bag list. `mod` may be
// empty (a file without modulators).
std::vector<Bag> readBags(const Reader& r, const Chunk& bag, const Chunk& gen, const Chunk& mod, size_t bagFrom,
                          size_t bagTo) {
    std::vector<Bag> out;
    const size_t nBags = bag.size / 4, nGens = gen.size / 4, nMods = mod.size / 10;
    for (size_t b = bagFrom; b < bagTo && b + 1 < nBags; ++b) {
        const size_t g0 = r.u16(bag.at + b * 4), g1 = r.u16(bag.at + (b + 1) * 4);
        Bag z;
        for (size_t g = g0; g < g1 && g < nGens; ++g) {
            const int oper = r.u16(gen.at + g * 4);
            if (oper >= 0 && oper < GenCount) z.gens.v[oper] = r.s16(gen.at + g * 4 + 2);
        }
        const size_t m0 = r.u16(bag.at + b * 4 + 2), m1 = r.u16(bag.at + (b + 1) * 4 + 2);
        for (size_t m = m0; m < m1 && m < nMods; ++m) {
            const size_t a = mod.at + m * 10;
            SfModulator md{r.u16(a), r.u16(a + 2), r.u16(a + 6), r.u16(a + 8), r.s16(a + 4)};
            if (md.dest & 0x8000) continue;  // linked to another modulator: not supported
            auto same = std::find_if(z.mods.begin(), z.mods.end(), [&](const SfModulator& o) { return o.sameKind(md); });
            if (same != z.mods.end()) *same = md;  // a later identical one replaces it (SF2.04 7.4)
            else z.mods.push_back(md);
        }
        out.push_back(std::move(z));
    }
    return out;
}

// Instrument modulators of a zone: the zone's own, plus its instrument's global ones that
// it does not replace.
std::vector<SfModulator> mergeModulators(const std::vector<SfModulator>& local, const std::vector<SfModulator>* global) {
    std::vector<SfModulator> out = local;
    if (global)
        for (const SfModulator& g : *global)
            if (std::none_of(local.begin(), local.end(), [&](const SfModulator& l) { return l.sameKind(g); }))
                out.push_back(g);
    return out;
}

// SF2.04 8.2.1: a controller value 0 ... 1 through the source's direction, polarity and curve.
double mapSource(uint16_t src, double x) {
    const bool negative = src & 0x0100, bipolar = src & 0x0200;
    const int type = src >> 10;
    if (negative) x = 1.0 - x;
    auto curve = [type](double v) {
        v = std::clamp(v, 0.0, 1.0);
        auto concave = [](double u) { return u >= 1.0 ? 1.0 : std::clamp(-(5.0 / 12.0) * std::log10(1.0 - u), 0.0, 1.0); };
        switch (type) {
            case 1: return concave(v);
            case 2: return 1.0 - concave(1.0 - v);  // convex
            case 3: return v >= 0.5 ? 1.0 : 0.0;    // switch
            default: return v;
        }
    };
    if (!bipolar) return curve(x);
    const double s = 2.0 * x - 1.0;
    if (type == 3) return s >= 0 ? 1.0 : -1.0;
    return s >= 0 ? curve(s) : -curve(-s);
}

// The raw value 0 ... 1 of a source for a note.
double sourceValue(uint16_t src, int velocity, int key) {
    const int index = src & 0x7f;
    if (src & 0x0080) {  // a MIDI controller at its default position
        const int cc = index == 7 ? 100 : index == 10 ? 64 : index == 11 ? 127 : 0;
        return cc / 127.0;
    }
    switch (index) {
        case 0: return 1.0;              // no controller: counts as 1
        case 2: return velocity / 127.0;
        case 3: return key / 127.0;
        case 14: return 0.5;             // pitch wheel at rest
        case 16: return 2.0 / 127.0;     // pitch wheel sensitivity: 2 semitones
        default: return 0.0;             // pressure
    }
}

}  // namespace

double modulatorValue(const SfModulator& m, int velocity, int key) {
    // "No controller" as the primary source makes the modulator do nothing (as in FluidSynth).
    if ((m.src & 0x00ff) == 0) return 0.0;
    const double a = mapSource(m.src, sourceValue(m.src, velocity, key));
    const double b = (m.amountSrc & 0x00ff) == 0 ? 1.0 : mapSource(m.amountSrc, sourceValue(m.amountSrc, velocity, key));
    double v = m.amount * a * b;
    if (m.transform == 2) v = std::abs(v);
    return v;
}

double SfZone::Filter::at(double t) const {
    double e = 0.0;  // modulation envelope level 0 ... 1
    if (envCents != 0.0 && t >= delayS) {
        t -= delayS;
        if (t < attackS) e = t / attackS;
        else if ((t -= attackS) < holdS) e = 1.0;
        else e = decayS <= 0.0 ? sustain : std::max(sustain, 1.0 - (t - holdS) / decayS);  // linear, full-scale time
    }
    return std::clamp(baseCents + e * envCents, 1500.0, 13500.0);
}

SfZone::Filter SfZone::filterFor(int velocity, int key) const {
    auto secs = [](double tc) { return tc <= -12000 ? 0.0 : std::pow(2.0, tc / 1200.0); };
    Filter f;
    f.baseCents = filterFcCents;
    f.envCents = modEnvToFilterFc;
    for (const SfModulator& m : modulators) {
        if (m.dest == 8) f.baseCents += modulatorValue(m, velocity, key);
        else if (m.dest == 11) f.envCents += modulatorValue(m, velocity, key);
    }
    f.delayS = secs(modDelayTc);
    f.attackS = secs(modAttackTc);
    f.holdS = secs(modHoldTc + keyToModHold * (60 - key));
    f.decayS = secs(modDecayTc + keyToModDecay * (60 - key));
    f.sustain = 1.0 - std::clamp(modSustain, 0.0, 1000.0) / 1000.0;
    return f;
}

namespace {

bool isGlobal(const Bag& z, int terminal) { return !z.gens.v[terminal].has_value(); }

int value(const GenSet& local, const GenSet* global, int g, int def) {
    if (local.v[g]) return *local.v[g];
    if (global && global->v[g]) return *global->v[g];
    return def;
}

std::vector<float> asFloat(const std::vector<double>& x) {
    std::vector<float> out(x.size());
    for (size_t i = 0; i < x.size(); ++i) out[i] = static_cast<float>(x[i]);
    return out;
}

// RBJ biquad, transposed direct form II.
struct Biquad {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    void process(std::vector<double>& x) const {
        double z1 = 0, z2 = 0;
        for (double& v : x) {
            const double y = b0 * v + z1;
            z1 = b1 * v - a1 * y + z2;
            z2 = b2 * v - a2 * y;
            v = y;
        }
    }
    static Biquad lowpass(double f, double sr, double q = 0.7071) {
        const double w = 2 * kPi * f / sr, alpha = std::sin(w) / (2 * q), c = std::cos(w), a0 = 1 + alpha;
        return {(1 - c) / 2 / a0, (1 - c) / a0, (1 - c) / 2 / a0, -2 * c / a0, (1 - alpha) / a0};
    }
    // A low-pass whose cut-off follows cutoff(t) (Hz, t in seconds), new coefficients every
    // 32 samples; the state carries over, so the sweep is smooth.
    template <class F>
    static void sweep(std::vector<double>& x, double sr, double q, F cutoff) {
        double z1 = 0, z2 = 0;
        constexpr size_t kBlock = 32;
        for (size_t a = 0; a < x.size(); a += kBlock) {
            const Biquad b = lowpass(cutoff(static_cast<double>(a) / sr), sr, q);
            for (size_t i = a; i < std::min(x.size(), a + kBlock); ++i) {
                const double v = x[i], y = b.b0 * v + z1;
                z1 = b.b1 * v - b.a1 * y + z2;
                z2 = b.b2 * v - b.a2 * y;
                x[i] = y;
            }
        }
    }
    static Biquad peak(double f, double q, double gainDb, double sr) {
        const double A = std::pow(10.0, gainDb / 40.0), w = 2 * kPi * f / sr, alpha = std::sin(w) / (2 * q);
        const double c = std::cos(w), a0 = 1 + alpha / A;
        return {(1 + alpha * A) / a0, -2 * c / a0, (1 - alpha * A) / a0, -2 * c / a0, (1 - alpha / A) / a0};
    }
    static Biquad highShelf(double f, double gainDb, double sr) {
        const double A = std::pow(10.0, gainDb / 40.0), w = 2 * kPi * f / sr, c = std::cos(w);
        const double alpha = std::sin(w) / 2 * std::sqrt(2.0), sa = 2 * std::sqrt(A) * alpha;
        const double a0 = (A + 1) - (A - 1) * c + sa;
        return {A * ((A + 1) + (A - 1) * c + sa) / a0, -2 * A * ((A - 1) + (A + 1) * c) / a0,
                A * ((A + 1) + (A - 1) * c - sa) / a0, 2 * ((A - 1) - (A + 1) * c) / a0,
                ((A + 1) - (A - 1) * c - sa) / a0};
    }
};

double seconds(double timecents) { return timecents <= -12000 ? 0.0 : std::pow(2.0, timecents / 1200.0); }

// Samples before the string sounds in a recorded note. GeneralUser's nylon samples start up
// to 50 ms before the pluck (steel up to 20 ms, different for every key), which made the tab
// play late and smeared chords. The onset is where the level first reaches -20 dB of the
// sample's peak (in its first 0.5 s), minus 2 ms so the pluck itself is kept.
long leadInSamples(const SoundFont& f, const SfZone& z) {
    if (z.sample < 0 || static_cast<size_t>(z.sample) >= f.samples.size()) return 0;
    const SfSample& s = f.samples[static_cast<size_t>(z.sample)];
    const long start = std::max<long>(0, static_cast<long>(s.start) + z.startOffset);
    const long end = std::min<long>(static_cast<long>(f.data.size()), static_cast<long>(s.end) + z.endOffset);
    const long scan = std::min<long>(end, start + static_cast<long>(0.5 * s.sampleRate));
    int peak = 0;
    for (long i = start; i < scan; ++i) peak = std::max(peak, std::abs(static_cast<int>(f.data[static_cast<size_t>(i)])));
    if (peak < 64) return 0;
    const int threshold = std::max(1, static_cast<int>(peak * 0.1));  // -20 dB: above the finger noise before the pluck
    for (long i = start; i < scan; ++i)
        if (std::abs(static_cast<int>(f.data[static_cast<size_t>(i)])) >= threshold)
            return std::max<long>(0, i - start - s.sampleRate / 500);
    return 0;
}

}  // namespace

// ------------------------------------------------------------------ parsing

const SfPreset* SoundFont::preset(int bank, int program) const {
    for (const SfPreset& p : presets)
        if (p.bank == bank && p.program == program) return &p;
    return nullptr;
}

std::shared_ptr<const SoundFont> parseSoundFont(const std::vector<uint8_t>& bytes) {
    const Reader r{bytes.data(), bytes.size()};
    if (bytes.size() < 12 || r.id(0) != "RIFF" || r.id(8) != "sfbk") throw std::runtime_error("Not a SoundFont 2 file");
    const size_t riffEnd = std::min(bytes.size(), static_cast<size_t>(r.u32(4)) + 8);
    const auto top = chunks(r, 12, riffEnd);
    if (!top.count("sdta") || !top.count("pdta")) throw std::runtime_error("SoundFont: missing sdta or pdta");
    const auto sdta = chunks(r, top.at("sdta").at, top.at("sdta").at + top.at("sdta").size);
    const auto pdta = chunks(r, top.at("pdta").at, top.at("pdta").at + top.at("pdta").size);
    for (const char* need : {"phdr", "pbag", "pgen", "inst", "ibag", "igen", "shdr"})
        if (!pdta.count(need)) throw std::runtime_error(std::string("SoundFont: missing ") + need);
    if (!sdta.count("smpl")) throw std::runtime_error("SoundFont: no sample data");

    auto font = std::make_shared<SoundFont>();
    const Chunk smpl = sdta.at("smpl");
    font->data.resize(smpl.size / 2);
    std::memcpy(font->data.data(), bytes.data() + smpl.at, font->data.size() * 2);  // little-endian host

    const Chunk shdr = pdta.at("shdr");
    for (size_t i = 0; i + 1 < shdr.size / 46; ++i) {  // the last record is the EOS terminator
        const size_t a = shdr.at + i * 46;
        SfSample s;
        s.name = r.name(a);
        s.start = r.u32(a + 20);
        s.end = r.u32(a + 24);
        s.loopStart = r.u32(a + 28);
        s.loopEnd = r.u32(a + 32);
        s.sampleRate = static_cast<int>(r.u32(a + 36));
        s.originalPitch = bytes[a + 40];
        s.pitchCorrection = static_cast<int8_t>(bytes[a + 41]);
        const auto limit = static_cast<uint32_t>(font->data.size());
        s.end = std::min(s.end, limit);
        s.start = std::min(s.start, s.end);
        if (s.sampleRate <= 0) s.sampleRate = 44100;
        if (s.originalPitch > 127) s.originalPitch = 60;
        font->samples.push_back(s);
    }

    const Chunk inst = pdta.at("inst"), ibag = pdta.at("ibag"), igen = pdta.at("igen");
    const size_t nInst = inst.size / 22;
    const Chunk phdr = pdta.at("phdr"), pbag = pdta.at("pbag"), pgen = pdta.at("pgen");
    const Chunk pmod = pdta.count("pmod") ? pdta.at("pmod") : Chunk{}, imod = pdta.count("imod") ? pdta.at("imod") : Chunk{};
    const size_t nPresets = phdr.size / 38;
    for (size_t p = 0; p + 1 < nPresets; ++p) {
        const size_t a = phdr.at + p * 38;
        SfPreset preset;
        preset.name = r.name(a);
        preset.program = r.u16(a + 20);
        preset.bank = r.u16(a + 22);
        const auto pzones = readBags(r, pbag, pgen, pmod, r.u16(a + 24), r.u16(a + 38 + 24));
        const GenSet* pglobal = !pzones.empty() && isGlobal(pzones[0], InstrumentGen) ? &pzones[0].gens : nullptr;
        const std::vector<SfModulator>* pglobalMods =
            !pzones.empty() && isGlobal(pzones[0], InstrumentGen) ? &pzones[0].mods : nullptr;
        for (const Bag& pz : pzones) {
            if (isGlobal(pz, InstrumentGen)) continue;
            const int ii = *pz.gens.v[InstrumentGen];
            if (ii < 0 || static_cast<size_t>(ii) + 1 >= nInst) continue;
            const size_t ia = inst.at + static_cast<size_t>(ii) * 22;
            const auto izones = readBags(r, ibag, igen, imod, r.u16(ia + 20), r.u16(ia + 22 + 20));
            const GenSet* iglobal = !izones.empty() && isGlobal(izones[0], SampleId) ? &izones[0].gens : nullptr;
            const std::vector<SfModulator>* iglobalMods =
                !izones.empty() && isGlobal(izones[0], SampleId) ? &izones[0].mods : nullptr;
            const std::vector<SfModulator> presetMods = mergeModulators(pz.mods, pglobalMods);
            // Preset zone value added to the instrument value (preset global as default).
            auto padd = [&](int g) { return value(pz.gens, pglobal, g, 0); };
            const GenSet& pr = pz.gens;
            const int pkLo = pr.v[KeyRange] ? pr.lo(KeyRange) : (pglobal ? pglobal->lo(KeyRange) : 0);
            const int pkHi = pr.v[KeyRange] ? pr.hi(KeyRange) : (pglobal ? pglobal->hi(KeyRange) : 127);
            const int pvLo = pr.v[VelRange] ? pr.lo(VelRange) : (pglobal ? pglobal->lo(VelRange) : 0);
            const int pvHi = pr.v[VelRange] ? pr.hi(VelRange) : (pglobal ? pglobal->hi(VelRange) : 127);
            for (const Bag& iz : izones) {
                if (isGlobal(iz, SampleId)) continue;
                const int sid = *iz.gens.v[SampleId];
                if (sid < 0 || static_cast<size_t>(sid) >= font->samples.size()) continue;
                const GenSet& g = iz.gens;
                auto iv = [&](int gen, int def) { return value(g, iglobal, gen, def); };
                auto range = [&](int gen, bool hiEnd) {
                    if (g.v[gen]) return hiEnd ? g.hi(gen) : g.lo(gen);
                    if (iglobal && iglobal->v[gen]) return hiEnd ? iglobal->hi(gen) : iglobal->lo(gen);
                    return hiEnd ? 127 : 0;
                };
                SfZone z;
                z.keyLo = std::max(range(KeyRange, false), pkLo);
                z.keyHi = std::min(range(KeyRange, true), pkHi);
                z.velLo = std::max(range(VelRange, false), pvLo);
                z.velHi = std::min(range(VelRange, true), pvHi);
                if (z.keyLo > z.keyHi || z.velLo > z.velHi) continue;
                z.sample = sid;
                z.startOffset = iv(StartAddrs, 0) + 32768L * iv(StartAddrsCoarse, 0);
                z.endOffset = iv(EndAddrs, 0) + 32768L * iv(EndAddrsCoarse, 0);
                z.loopStartOffset = iv(StartLoopAddrs, 0) + 32768L * iv(StartLoopAddrsCoarse, 0);
                z.loopEndOffset = iv(EndLoopAddrs, 0) + 32768L * iv(EndLoopAddrsCoarse, 0);
                z.rootKey = iv(RootKey, -1);
                z.coarseTune = iv(CoarseTune, 0) + padd(CoarseTune);
                z.fineTune = iv(FineTune, 0) + padd(FineTune);
                z.scaleTuning = iv(ScaleTuning, 100) + padd(ScaleTuning);
                z.sampleModes = iv(SampleModes, 0) & 3;
                z.attenuationCb = iv(Attenuation, 0) + padd(Attenuation);
                z.pan = iv(Pan, 0) + padd(Pan);
                z.filterFcCents = iv(FilterFc, 13500) + padd(FilterFc);
                z.filterQCb = iv(FilterQ, 0) + padd(FilterQ);
                z.delayTc = iv(DelayVolEnv, -12000) + padd(DelayVolEnv);
                z.attackTc = iv(AttackVolEnv, -12000) + padd(AttackVolEnv);
                z.holdTc = iv(HoldVolEnv, -12000) + padd(HoldVolEnv);
                z.decayTc = iv(DecayVolEnv, -12000) + padd(DecayVolEnv);
                z.sustainCb = iv(SustainVolEnv, 0) + padd(SustainVolEnv);
                z.releaseTc = iv(ReleaseVolEnv, -12000) + padd(ReleaseVolEnv);
                z.keyToHold = iv(KeyToHold, 0) + padd(KeyToHold);
                z.keyToDecay = iv(KeyToDecay, 0) + padd(KeyToDecay);
                z.modDelayTc = iv(DelayModEnv, -12000) + padd(DelayModEnv);
                z.modAttackTc = iv(AttackModEnv, -12000) + padd(AttackModEnv);
                z.modHoldTc = iv(HoldModEnv, -12000) + padd(HoldModEnv);
                z.modDecayTc = iv(DecayModEnv, -12000) + padd(DecayModEnv);
                z.modSustain = iv(SustainModEnv, 0) + padd(SustainModEnv);
                z.modReleaseTc = iv(ReleaseModEnv, -12000) + padd(ReleaseModEnv);
                z.keyToModHold = iv(KeyToModHold, 0) + padd(KeyToModHold);
                z.keyToModDecay = iv(KeyToModDecay, 0) + padd(KeyToModDecay);
                z.modEnvToFilterFc = iv(ModEnvToFilterFc, 0) + padd(ModEnvToFilterFc);
                z.modulators = mergeModulators(iz.mods, iglobalMods);
                z.modulators.insert(z.modulators.end(), presetMods.begin(), presetMods.end());
                preset.zones.push_back(z);
            }
        }
        font->presets.push_back(std::move(preset));
    }
    return font;
}

std::shared_ptr<const SoundFont> loadSoundFont(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) throw std::runtime_error("Cannot open " + file.string());
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return parseSoundFont(bytes);
}

// ------------------------------------------------------------------ the voice

SampledGuitar::SampledGuitar(std::shared_ptr<const SoundFont> font, const SfPreset* preset, std::string name,
                             int sampleRate, unsigned seed, ToneSettings tone)
    : font_(std::move(font)), preset_(preset), name_(std::move(name)), sr_(sampleRate), seed_(seed), tone_(tone) {
    if (!font_ || !preset_) return;
    // Found once per preset of a loaded font (a voice is made for every render and preview).
    static std::mutex mutex;
    static std::map<std::pair<const SoundFont*, const SfPreset*>, std::vector<long>> cache;
    std::lock_guard lock(mutex);
    auto& lead = cache[{font_.get(), preset_}];
    if (lead.size() != preset_->zones.size()) {
        lead.clear();
        for (const SfZone& z : preset_->zones) lead.push_back(leadInSamples(*font_, z));
    }
    leadIn_ = lead;
}

std::vector<float> SampledGuitar::renderNote(const PerformanceNote& note, int stringCount) const {
    (void)stringCount;
    if (!font_ || !preset_) return {};
    const ToneSettings& ts = tone_;
    const double sr = sr_;
    const double var = std::clamp(ts.variation, 0.0, 1.0);
    unsigned noteSeed = seed_ + static_cast<unsigned>(note.pitch * 31 + note.string * 7919);
    if (var > 0.0) noteSeed += static_cast<unsigned>(std::llround(note.startS * 1000.0)) * 2654435761u;
    std::mt19937 rng(noteSeed);
    std::uniform_real_distribution<double> jitter(-1.0, 1.0);

    const double vRaw = std::clamp(note.velocity * (1.0 + 0.08 * var * jitter(rng)), 0.02, 1.0);
    const double dyn = std::clamp(ts.dynamics, 0.0, 1.0);
    const double velocity = std::clamp(0.65 + (vRaw - 0.65) * (0.3 + 1.0 * dyn), 0.03, 1.0);
    const int vel127 = std::clamp(static_cast<int>(std::lround(velocity * 127)), 1, 127);
    const int key = std::clamp(note.pitch, 0, 127);

    // Zones for this key and velocity; without a velocity match, the nearest layer.
    std::vector<const SfZone*> zones;
    for (const SfZone& z : preset_->zones)
        if (key >= z.keyLo && key <= z.keyHi && vel127 >= z.velLo && vel127 <= z.velHi) zones.push_back(&z);
    if (zones.empty()) {
        const SfZone* best = nullptr;
        int bestD = 1 << 30;
        for (const SfZone& z : preset_->zones) {
            const int dk = key < z.keyLo ? z.keyLo - key : key > z.keyHi ? key - z.keyHi : 0;
            const int dv = vel127 < z.velLo ? z.velLo - vel127 : vel127 > z.velHi ? vel127 - z.velHi : 0;
            if (dk * 1000 + dv < bestD) bestD = dk * 1000 + dv, best = &z;
        }
        if (best) zones.push_back(best);
    }
    if (zones.empty()) return {};

    const bool muted = note.articulation == Articulation::Muted;
    const bool palm = note.articulation == Articulation::PalmMuted;
    const double sustain = std::clamp(ts.sustain, 0.3, 2.0) * (1.0 + 0.1 * var * jitter(rng));
    const PitchCurve curve = pitchCurveFor(velocity, ts.detune, noteSeed);
    // Small round-robin: start a few samples into the attack (or not), a hair of extra tuning.
    const double cents0 = note.detuneCents + jitter(rng) * 1.0 * var;

    const double releaseMul = std::clamp(ts.release, 0.25, 4.0);
    double releaseS = 0.25 * releaseMul;
    for (const SfZone* z : zones) releaseS = std::max(releaseS, std::min(seconds(z->releaseTc), 1.5) * releaseMul);
    if (muted) releaseS = 0.03;
    else if (palm) releaseS = 0.08;
    const double held = muted ? 0.04 : palm ? std::min(note.durationS, 0.35) : note.durationS;
    const long nSamples = static_cast<long>((held + releaseS * 1.2) * sr) + 1;
    std::vector<double> out(static_cast<size_t>(nSamples), 0.0);
    const long releaseAt = static_cast<long>(held * sr);
    // Start every zone at the pluck (one shift for all zones, so stereo pairs stay aligned).
    long lead = 1L << 30;
    for (const SfZone* z : zones) {
        const auto idx = static_cast<size_t>(z - preset_->zones.data());
        lead = std::min(lead, idx < leadIn_.size() ? leadIn_[idx] : 0L);
    }

    // Tone: velocity and the tone control move a gentle low-pass (with the zone's own filter
    // below); a pick adds bite.
    const double tone = std::clamp(ts.tone, -1.0, 1.0), attack = std::clamp(ts.attack, 0.0, 1.0);
    double lp = 9000.0 * std::pow(2.0, 1.3 * tone) * (0.55 + 0.45 * velocity);
    if (palm) lp = std::min(lp, 900.0);
    if (muted) lp = std::min(lp, 1500.0);

    std::vector<double> zoneOut;
    for (const SfZone* z : zones) {
        const SfSample& s = font_->samples[static_cast<size_t>(z->sample)];
        const long start = std::max<long>(0, static_cast<long>(s.start) + z->startOffset);
        const long end = std::min<long>(static_cast<long>(font_->data.size()), static_cast<long>(s.end) + z->endOffset);
        if (end - start < 4) continue;
        long loopStart = static_cast<long>(s.loopStart) + z->loopStartOffset;
        long loopEnd = static_cast<long>(s.loopEnd) + z->loopEndOffset;
        const bool loops = (z->sampleModes == 1 || z->sampleModes == 3) && loopEnd - loopStart >= 8 &&
                           loopStart >= start && loopEnd <= end;
        const int root = z->rootKey >= 0 ? z->rootKey : s.originalPitch;
        const double cents = (key - root) * z->scaleTuning + z->coarseTune * 100.0 + z->fineTune + s.pitchCorrection +
                             cents0;
        const double baseRate = std::pow(2.0, cents / 1200.0) * s.sampleRate / sr;
        // Envelope (SF2: delay, linear attack, hold, decay in dB to sustain, release in dB).
        const double delay = seconds(z->delayTc), attack = seconds(z->attackTc);
        const double hold = seconds(z->holdTc + z->keyToHold * (60 - key));
        double decay = seconds(z->decayTc + z->keyToDecay * (60 - key));  // Sustain: applySustain below
        const double sustainDb = -std::clamp(z->sustainCb, 0.0, 1440.0) / 10.0;
        if (decay <= 0.0) decay = 1e-3;
        const double decayDbPerS = 100.0 / decay;
        const double releaseDbPerS =
            100.0 / std::max(muted ? 0.03 : palm ? 0.08 : seconds(z->releaseTc) * releaseMul, 0.02);
        // Attenuation scaled by 0.4 like EMU hardware and FluidSynth (banks are voiced for it).
        // The default velocity -> attenuation modulator (96 dB) is too steep for a guitar:
        // velocity follows the KS voice instead, shaped by ToneSettings::dynamics.
        const double gainDb = -z->attenuationCb / 10.0 * 0.4;
        const double velGain = 0.12 + 0.88 * std::pow(velocity, 1.3);
        const double gain = std::pow(10.0, gainDb / 20.0) * velGain;

        const long skip = loops && start + lead >= loopStart ? 0 : lead;
        zoneOut.assign(static_cast<size_t>(nSamples), 0.0);
        double pos = static_cast<double>(start + skip);
        double levelDb = 0.0;      // decay/release level
        double releaseFrom = 0.0;  // envelope amplitude when the release starts
        bool released = false;
        constexpr long kBlock = 32;
        for (long i = 0; i < nSamples; i += kBlock) {
            const double t = static_cast<double>(i) / sr;
            const double rate = baseRate * std::pow(2.0, curve.at(t) / 1200.0);
            // Envelope at this block.
            double env;
            if (t < delay) env = 0.0;
            else if (t < delay + attack) env = (t - delay) / std::max(attack, 1e-6);
            else if (t < delay + attack + hold) env = 1.0;
            else {
                levelDb = std::max(sustainDb, -decayDbPerS * (t - delay - attack - hold));
                env = std::pow(10.0, levelDb / 20.0);
            }
            if (i >= releaseAt) {
                if (!released) {
                    released = true;
                    releaseFrom = env;
                }
                const double tr = static_cast<double>(i - releaseAt) / sr;
                env = releaseFrom * std::pow(10.0, -releaseDbPerS * tr / 20.0);
            }
            if (env < 1e-5 && t > delay + attack + hold) {
                if (released || !loops) break;
            }
            for (long j = i; j < std::min(nSamples, i + kBlock); ++j) {
                const long k = static_cast<long>(std::floor(pos));
                if (!loops && k + 2 >= end) break;
                const double f = pos - static_cast<double>(k);
                auto at = [&](long q) {
                    if (loops && q >= loopEnd) q = loopStart + (q - loopEnd) % (loopEnd - loopStart);
                    return q >= start && q < end ? font_->data[static_cast<size_t>(q)] / 32768.0 : 0.0;
                };
                const double y0 = at(k - 1), y1 = at(k), y2 = at(k + 1), y3 = at(k + 2);
                const double v = y1 + 0.5 * f * (y2 - y0 + f * (2 * y0 - 5 * y1 + 4 * y2 - y3 +
                                                                 f * (3 * (y1 - y2) + y3 - y0)));
                zoneOut[static_cast<size_t>(j)] = gain * env * v;
                pos += rate;
                if (loops && pos >= static_cast<double>(loopEnd)) pos -= static_cast<double>(loopEnd - loopStart);
            }
        }
        // A sample started after its lead-in begins with a 1 ms fade, never a step.
        if (skip > 0) {
            const size_t fadeIn = std::min(zoneOut.size(), static_cast<size_t>(0.001 * sr) + 1);
            for (size_t i = 0; i < fadeIn; ++i)
                zoneOut[i] *= 0.5 - 0.5 * std::cos(kPi * static_cast<double>(i) / static_cast<double>(fadeIn));
        }
        // The zone's own low-pass (swept by its modulation envelope), under the tone low-pass:
        // per zone, so a dark layer (Ichiyanagi's low-string knock) no longer darkens the others.
        const SfZone::Filter filter = z->filterFor(vel127, key);
        const double q = 0.7071 * std::pow(10.0, std::clamp(z->filterQCb, 0.0, 960.0) / 200.0);
        auto cutoff = [&](double t) { return std::min({lp, 8.176 * std::pow(2.0, filter.at(t) / 1200.0), 0.45 * sr}); };
        if (filter.moves()) {
            Biquad::sweep(zoneOut, sr, q, cutoff);
        } else if (const double fc = cutoff(0.0); fc < 0.45 * sr) {
            Biquad::lowpass(fc, sr, q).process(zoneOut);
        }
        for (size_t i = 0; i < zoneOut.size(); ++i) out[i] += zoneOut[i];
    }
    if (zones.size() > 1) {
        // Stereo pairs (left + right zones) and layers: keep the level of one zone.
        for (double& v : out) v *= 1.0 / std::sqrt(static_cast<double>(zones.size()));
    }
    // Sustain and Attack shape the level (envelope_shape.h): the recording decays by itself,
    // so the SF2 envelope alone hardly changed anything.
    if (!muted && !palm) applySustain(out, sr, sustain, static_cast<size_t>(releaseAt));
    if (!muted) applyAttack(out, sr, ts.attack);

    if (tone < -0.3) Biquad::lowpass(std::min(lp * 1.4, 0.45 * sr), sr).process(out);
    const double bite = 6.0 * (attack - 0.35);  // dB above 3 kHz
    if (std::abs(bite) > 0.3) Biquad::highShelf(3000.0, bite, sr).process(out);
    const double body = std::clamp(ts.body, 0.0, 1.0);
    if (std::abs(body - 0.5) > 0.02) Biquad::peak(200.0, 1.0, 8.0 * (body - 0.5), sr).process(out);
    const double g = 0.9 * (tone < 0 ? 1.0 - 0.15 * tone : 1.0);
    for (double& v : out) v *= g;
    std::vector<float> result = asFloat(out);
    const size_t fade = std::min(result.size(), static_cast<size_t>(0.005 * sr));
    for (size_t i = 0; i < fade; ++i) result[result.size() - fade + i] *= 1.f - static_cast<float>(i) / fade;
    return result;
}

}  // namespace fl
