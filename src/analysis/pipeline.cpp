#include "analysis/pipeline.h"

#include <algorithm>
#include <cmath>

#include "analysis/confidence_model.h"
#include "analysis/dynamics.h"
#include "analysis/note_cleanup.h"
#include "analysis/techniques.h"
#include "dsp/onset.h"
#include "dsp/resample.h"

namespace fl {

AnalysisIntermediate computeActivations(const AnalysisRequest& req, BasicPitchModel& model, const ProgressFn& progress,
                                        const std::atomic<bool>* cancel, GuitarModel* guitar) {
    const bool useGuitar = req.settings.noteModel == NoteModel::Guitar;
    if (useGuitar && !guitar) throw ModelError("The guitar model is not loaded");
    AnalysisIntermediate im;
    const double total = static_cast<double>(req.mono.size()) / req.sampleRate;
    double start = 0.0, end = total;
    if (req.range) {
        start = std::clamp(req.range->first, 0.0, total);
        end = std::clamp(req.range->second, start, total);
    }
    im.analysedStartS = start;
    im.analysedEndS = end;
    auto report = [&](double v) {
        if (progress) progress(std::clamp(v, 0.0, 1.0));
    };
    const size_t a = static_cast<size_t>(start * req.sampleRate);
    const size_t b = static_cast<size_t>(end * req.sampleRate);
    std::vector<float> section(req.mono.begin() + static_cast<long>(a), req.mono.begin() + static_cast<long>(b));
    report(0.02);
    std::vector<float> x22 = resampleMono(section, req.sampleRate, kBasicPitchSampleRate);
    if (cancel && cancel->load()) throw AnalysisCancelled();
    report(0.08);
    // With the guitar model, Basic Pitch is the quick part (~3 % of the time).
    const double bpEnd = useGuitar ? 0.12 : 0.88;
    im.acts = model.activations(x22, [&](double p) { report(0.08 + (bpEnd - 0.08) * p); }, cancel);
    if (cancel && cancel->load()) throw AnalysisCancelled();
    if (useGuitar) {
        const std::vector<float> x16 = resampleMono(section, req.sampleRate, kGuitarModelSampleRate);
        im.guitarRolls = guitar->rolls(x16, [&](double p) { report(bpEnd + (0.88 - bpEnd) * p); }, cancel);
        im.guitarModel = true;
        im.guitarNotes = guitarNotes(im.guitarRolls);
        // Notes in the padding after the section are dropped.
        const double len = end - start;
        std::erase_if(im.guitarNotes, [len](const RawNote& n) { return n.startS >= len; });
        for (RawNote& n : im.guitarNotes) n.endS = std::min(n.endS, len);
    }
    im.envelope = onsetEnvelope(x22, kBasicPitchSampleRate);
    im.audio22k = std::move(x22);
    report(0.9);
    return im;
}

DecodingSettings decodingSettings(const AnalysisRequest& req) {
    DecodingSettings ds;
    ds.onsetThreshold = req.settings.onsetThreshold;
    ds.frameThreshold = req.settings.frameThreshold;
    ds.minNoteMs = std::max(30.0, req.settings.minNoteMs);
    ds.softFrameThreshold = req.softFrameThreshold;
    ds.softOnsetThreshold = req.softOnsetThreshold;
    ds.minPitch = req.instrument.lowestPitch() - 1;
    ds.maxPitch = req.instrument.highestPitch() + 1;
    return ds;
}

AnalysisResult decodeAnalysis(const AnalysisIntermediate& im, const AnalysisRequest& req) {
    if (im.guitarModel) {
        // The guitar model's notes need none of the Basic Pitch clean-up rules (they make
        // it worse: ideas/takmaling-resultat.md). Single-note mode still goes through the
        // rules, which reduce the notes to one line.
        AnalysisRequest r = req;
        r.cleanup.passthrough = req.settings.mode != AnalysisMode::Monophonic;
        AnalysisResult res = decodeAnalysisFromRaw(im, r, im.guitarNotes);
        res.model = GuitarModel::description();
        return res;
    }
    AnalysisResult res = decodeAnalysisFromRaw(im, req, decodeNotes(im.acts, decodingSettings(req)));
    res.model = BasicPitchModel::description();
    return res;
}

AnalysisResult decodeAnalysisFromRaw(const AnalysisIntermediate& im, const AnalysisRequest& req,
                                     std::vector<RawNote> raw) {
    AnalysisResult result;
    result.analysedStartS = im.analysedStartS;
    result.analysedEndS = im.analysedEndS;
    const double start = im.analysedStartS;

    CleanupSettings cs = req.cleanup;
    cs.mode = req.settings.mode;
    cs.minPitch = req.instrument.lowestPitch();
    cs.maxPitch = req.instrument.highestPitch();
    cs.minNoteS = req.settings.minNoteMs / 1000.0;
    result.notes = cleanupNotes(std::move(raw), im.acts, cs, &im.audio22k);
    if (req.settings.detectTechniques) detectTechniques(result.notes, im.acts, im.envelope, req.techniques, &im.audio22k,
                                                       im.guitarModel ? &im.guitarRolls : nullptr);
    estimateDynamics(result.notes, im.audio22k, kBasicPitchSampleRate);
    if (im.guitarModel && req.measuredGuitarSalience) {
        // The guitar model gives every note the same onset strength and nearly the same
        // velocity, which leaves the pulse tracker without accents. Use what the audio
        // says instead: the spectral-flux attack (relative to the median) and the played
        // dynamics. Clean-up and technique detection have already run.
        std::vector<double> plucks;
        for (const DetectedNote& n : result.notes) plucks.push_back(attackStrength(im.envelope, n.onsetS));
        std::vector<double> sorted = plucks;
        std::sort(sorted.begin(), sorted.end());
        const double med = sorted.empty() ? 1.0 : std::max(1e-6, sorted[sorted.size() / 2]);
        for (size_t i = 0; i < result.notes.size(); ++i) {
            DetectedNote& n = result.notes[i];
            n.onsetStrength = std::clamp(0.9 * plucks[i] / med, 0.05, 1.5);
            if (n.velocity > 0) n.amplitude = n.velocity;
        }
    }
    measureModelEvidence(result.notes, im.acts);
    for (DetectedNote& n : result.notes) {
        n.onsetS += start;
        n.offsetS += start;
    }

    if (req.settings.estimateTempo) {
        result.tempo = estimateTempo(im.envelope);
        for (double& t : result.tempo.beatTimes) t += start;
        std::vector<double> onsets;
        for (const DetectedNote& n : result.notes) onsets.push_back(n.onsetS);
        result.tempoFromNotes = tempoFromOnsets(onsets);
    }
    return result;
}

AnalysisResult analyzeRecording(const AnalysisRequest& req, BasicPitchModel& model, const ProgressFn& progress,
                                const std::atomic<bool>* cancel, GuitarModel* guitar) {
    const AnalysisIntermediate im = computeActivations(req, model, progress, cancel, guitar);
    AnalysisResult r = decodeAnalysis(im, req);
    if (progress) progress(1.0);
    return r;
}

}  // namespace fl
