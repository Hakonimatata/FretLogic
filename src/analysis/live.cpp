#include "analysis/live.h"

#include <algorithm>
#include <cmath>
#include <numeric>

#include "analysis/note_cleanup.h"
#include "analysis/pipeline.h"
#include "core/timing.h"
#include "dsp/resample.h"
#include "guitar/fingering.h"

namespace fl {

namespace {

// Frames of a and b (b after a) with time >= from, as one Activations.
Activations framesFrom(const Activations& a, const Activations& b, double from) {
    Activations out;
    auto take = [&](const Activations& x) {
        for (int f = x.frameAt(from); f < x.frames; ++f) {
            if (!out.times.empty() && x.times[static_cast<size_t>(f)] <= out.times.back()) continue;
            out.times.push_back(x.times[static_cast<size_t>(f)]);
            const size_t p = static_cast<size_t>(f) * kBasicPitchPitches;
            out.note.insert(out.note.end(), x.note.begin() + static_cast<long>(p),
                            x.note.begin() + static_cast<long>(p + kBasicPitchPitches));
            out.onset.insert(out.onset.end(), x.onset.begin() + static_cast<long>(p),
                             x.onset.begin() + static_cast<long>(p + kBasicPitchPitches));
            const size_t c = static_cast<size_t>(f) * kBasicPitchContourBins;
            if (!x.contour.empty())
                out.contour.insert(out.contour.end(), x.contour.begin() + static_cast<long>(c),
                                   x.contour.begin() + static_cast<long>(c + kBasicPitchContourBins));
        }
    };
    take(a);
    take(b);
    out.frames = static_cast<int>(out.times.size());
    if (out.contour.size() != out.times.size() * kBasicPitchContourBins) out.contour.clear();
    return out;
}

// Fallback when no fingering is feasible: the string with the lowest fret.
FretPosition lowestPosition(const Instrument& inst, int pitch) {
    FretPosition best{};
    bool found = false;
    for (int s = 1; s <= inst.stringCount(); ++s) {
        const FretPosition p{s, pitch - inst.effectiveOpenPitch(s)};
        if (inst.isValid(p) && (!found || p.fret < best.fret)) {
            best = p;
            found = true;
        }
    }
    return best;
}

}  // namespace

LiveTranscriber::LiveTranscriber(BasicPitchModel& model, int inputRate, Instrument instrument,
                                 AnalysisSettings settings)
    : model_(model), inRate_(inputRate), instrument_(std::move(instrument)), settings_(settings) {}

void LiveTranscriber::push(const float* samples, size_t n) { in_.insert(in_.end(), samples, samples + n); }

double LiveTranscriber::durationS() const { return static_cast<double>(in_.size()) / inRate_; }

void LiveTranscriber::resampleNew() {
    if (inRate_ == kBasicPitchSampleRate) {
        x22_.insert(x22_.end(), in_.begin() + static_cast<long>(inDone_), in_.end());
        inDone_ = in_.size();
        return;
    }
    // Blocks of M input samples give exactly L output samples, so pieces that start on
    // a block boundary resample to the same values as the whole take at once. A margin
    // of input on both sides covers the filter (35 input samples at 48 kHz).
    const int g = std::gcd(inRate_, kBasicPitchSampleRate);
    const size_t M = static_cast<size_t>(inRate_ / g), L = static_cast<size_t>(kBasicPitchSampleRate / g);
    const size_t margin = M * static_cast<size_t>(std::ceil(256.0 / static_cast<double>(M)));
    if (in_.size() < inDone_ + margin) return;
    const size_t blocks = (in_.size() - margin - inDone_) / M;
    if (blocks == 0) return;
    const size_t from = inDone_ >= margin ? inDone_ - margin : 0;
    const size_t to = inDone_ + blocks * M + margin;
    const std::vector<float> piece(in_.begin() + static_cast<long>(from), in_.begin() + static_cast<long>(to));
    const std::vector<float> out = resampleMono(piece, inRate_, kBasicPitchSampleRate);
    const size_t skip = (inDone_ - from) / M * L;
    const size_t count = blocks * L;
    x22_.insert(x22_.end(), out.begin() + static_cast<long>(skip), out.begin() + static_cast<long>(skip + count));
    inDone_ += blocks * M;
}

void LiveTranscriber::update() {
    resampleNew();
    if (x22_.empty()) return;
    Activations partial;
    nextWindow_ = model_.appendWindows(x22_, nextWindow_, acts_, &partial);
    const double now = static_cast<double>(x22_.size()) / kBasicPitchSampleRate;

    // Decode the recent part (from a little before the freeze line).
    const double from = std::max(0.0, freezeLine_ - 2.0);
    const Activations recent = framesFrom(acts_, partial, from);
    if (recent.frames == 0) return;
    AnalysisRequest req;
    req.instrument = instrument_;
    req.settings = settings_;
    std::vector<RawNote> raw = decodeNotes(recent, decodingSettings(req));
    CleanupSettings cs;
    cs.mode = settings_.mode;
    cs.minPitch = instrument_.lowestPitch();
    cs.maxPitch = instrument_.highestPitch();
    cs.minNoteS = settings_.minNoteMs / 1000.0;
    std::vector<DetectedNote> det = cleanupNotes(std::move(raw), recent, cs, &x22_);
    std::erase_if(det, [&](const DetectedNote& d) { return d.onsetS < freezeLine_; });
    std::sort(det.begin(), det.end(), [](const DetectedNote& a, const DetectedNote& b) { return a.onsetS < b.onsetS; });

    // Fingering of the recent notes, continuing from the last frozen ones (locked).
    std::vector<TabNote> tab;
    std::vector<LiveNote> live;
    for (const LiveNote& f : frozen_)
        if (f.onsetS > freezeLine_ - 2.0) {
            live.push_back(f);
            TabNote t;
            t.pitch = f.pitch;
            t.position = f.position;
            t.locked = true;
            t.onsetS = f.onsetS;
            t.durationS = f.offsetS - f.onsetS;
            tab.push_back(t);
        }
    const size_t lockedCount = tab.size();
    for (const DetectedNote& d : det) {
        LiveNote n{d.onsetS, d.offsetS, d.pitch, {}, d.confidence};
        live.push_back(n);
        TabNote t;
        t.pitch = d.pitch;
        t.onsetS = d.onsetS;
        t.durationS = d.durationS();
        t.confidence = d.confidence;
        tab.push_back(t);
    }
    // Ticks from time (120 BPM); onsets within 40 ms form one chord.
    constexpr double kTicksPerS = 2.0 * kPPQ;
    Tick chordTick = -1;
    double chordOnset = -1e9;
    for (TabNote& t : tab) {
        if (t.onsetS - chordOnset > 0.04) {
            chordOnset = t.onsetS;
            chordTick = static_cast<Tick>(std::llround(t.onsetS * kTicksPerS));
        }
        t.startTick = chordTick;
        t.durationTicks = std::max<Tick>(1, static_cast<Tick>(std::llround(t.durationS * kTicksPerS)));
    }
    const FingeringResult fr = optimizeFingering(tab, instrument_, weightsFor(FingeringPreset::Easiest));
    if (fr.feasible && fr.positions.size() == live.size())
        for (size_t i = lockedCount; i < live.size(); ++i) live[i].position = fr.positions[i];
    else
        for (size_t i = lockedCount; i < live.size(); ++i) live[i].position = lowestPosition(instrument_, live[i].pitch);

    // Freeze what is old enough.
    std::vector<LiveNote> recentNotes(live.begin() + static_cast<long>(lockedCount), live.end());
    const double newLine = now - kFreezeS;
    if (newLine > freezeLine_ + 2.0) {
        std::vector<LiveNote> keep;
        for (const LiveNote& n : recentNotes) (n.onsetS < newLine ? frozen_ : keep).push_back(n);
        recentNotes = std::move(keep);
        freezeLine_ = newLine;
    }
    notes_ = frozen_;
    notes_.insert(notes_.end(), recentNotes.begin(), recentNotes.end());
}

}  // namespace fl
