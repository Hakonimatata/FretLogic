#include "playback/performance.h"

#include <algorithm>
#include <cmath>
#include <future>
#include <thread>

namespace fl {

std::vector<PerformanceNote> tabToPerformance(const std::vector<TabNote>& notes, const Instrument& inst,
                                              const TempoMap& tempo, TimingMode mode) {
    std::vector<PerformanceNote> out;
    out.reserve(notes.size());
    for (const TabNote& n : notes) {
        if (!inst.isValid(n.position)) continue;
        double start, end;
        if (mode == TimingMode::Quantized) {
            start = tempo.ticksToSeconds(static_cast<double>(n.startTick));
            end = tempo.ticksToSeconds(static_cast<double>(n.endTick()));
        } else {
            start = n.onsetS;
            end = n.onsetS + n.durationS;
        }
        PerformanceNote p;
        p.string = n.position.string;
        p.fret = n.position.fret;
        p.pitch = inst.pitchAt(n.position);
        p.startS = start;
        p.durationS = std::max(end - start, 0.01);
        if (n.letRing) p.durationS = std::max(p.durationS, 4.0);  // rings until the string is played again
        p.velocity = n.velocity;
        if (n.technique == Technique::Bend) {
            p.pitch += std::clamp(n.bendSemitones, 1, 3);  // sounds at the target pitch
        } else if (n.technique == Technique::Harmonic) {
            // Natural harmonics: sounding pitch above the open string by node position.
            const int open = inst.effectiveOpenPitch(n.position.string);
            switch (n.position.fret) {
                case 12: p.pitch = open + 12; break;
                case 7: case 19: p.pitch = open + 19; break;
                case 5: case 24: p.pitch = open + 24; break;
                case 4: case 9: case 16: p.pitch = open + 28; break;
                default: break;
            }
            p.velocity *= 0.6;
        }
        p.sourceId = n.id;
        out.push_back(std::move(p));
    }
    std::stable_sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
        return a.startS != b.startS ? a.startS < b.startS : a.string < b.string;
    });
    return out;
}

std::vector<PerformanceNote> applyStringChoking(std::vector<PerformanceNote> notes) {
    std::stable_sort(notes.begin(), notes.end(), [](const auto& a, const auto& b) { return a.startS < b.startS; });
    std::vector<long> last(16, -1);
    for (size_t i = 0; i < notes.size(); ++i) {
        const int s = std::clamp(notes[i].string, 0, 15);
        const long prev = last[static_cast<size_t>(s)];
        if (prev >= 0) {
            PerformanceNote& p = notes[static_cast<size_t>(prev)];
            if (p.startS + p.durationS > notes[i].startS) p.durationS = std::max(notes[i].startS - p.startS, 0.005);
        }
        last[static_cast<size_t>(s)] = static_cast<long>(i);
    }
    return notes;
}

std::vector<float> renderPerformance(const std::vector<PerformanceNote>& input, const GuitarVoice& voice,
                                     int stringCount, double totalDurationS, double originS) {
    const int sr = voice.sampleRate();
    const std::vector<PerformanceNote> notes = applyStringChoking(input);
    // Render notes in parallel; each note is independent.
    std::vector<std::vector<float>> audio(notes.size());
    const unsigned workers = std::max(1u, std::min(8u, std::thread::hardware_concurrency()));
    std::vector<std::future<void>> jobs;
    for (unsigned w = 0; w < workers; ++w)
        jobs.push_back(std::async(std::launch::async, [&, w] {
            for (size_t i = w; i < notes.size(); i += workers) audio[i] = voice.renderNote(notes[i], stringCount);
        }));
    for (auto& j : jobs) j.get();

    double endS = totalDurationS;
    for (size_t i = 0; i < notes.size(); ++i)
        endS = std::max(endS, notes[i].startS - originS + static_cast<double>(audio[i].size()) / sr);
    std::vector<float> out(static_cast<size_t>(std::ceil(endS * sr)) + 1, 0.f);
    for (size_t i = 0; i < notes.size(); ++i) {
        const long start = std::max(0L, std::lround((notes[i].startS - originS) * sr));
        for (size_t k = 0; k < audio[i].size() && static_cast<size_t>(start) + k < out.size(); ++k)
            out[static_cast<size_t>(start) + k] += audio[i][k];
    }
    return out;
}

}  // namespace fl
