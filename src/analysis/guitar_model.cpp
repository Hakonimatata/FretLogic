#include "analysis/guitar_model.h"

#include <onnxruntime_cxx_api.h>

#include <algorithm>
#include <cmath>
#include <optional>

#include "core/paths.h"

namespace fl {

namespace {
constexpr int kSegment = 10 * kGuitarModelSampleRate;          // samples per segment
constexpr int kSegmentFrames = kSegment / (kGuitarModelSampleRate / kGuitarModelFps) + 1;  // 1001 (centred STFT)
constexpr int kBatch = 4;
constexpr int kMaxNoteFrames = 600;  // a note without an offset ends after 6 s
const char* kInput = "audio";
const char* kOutputs[4] = {"reg_onset", "reg_offset", "frame", "velocity"};
}  // namespace

struct GuitarModel::Impl {
    Ort::Env env{ORT_LOGGING_LEVEL_ERROR, "fretlogic-guitar"};
    Ort::SessionOptions options;
    std::unique_ptr<Ort::Session> session;
};

GuitarModel::GuitarModel(const std::filesystem::path& modelPath) : impl_(std::make_unique<Impl>()) {
    if (!std::filesystem::exists(modelPath))
        throw ModelError("Guitar model not found: " + pathToUtf8(modelPath) +
                         " (create it with tools/fetch_guitar_model.sh)");
    try {
        impl_->options.SetIntraOpNumThreads(0);
        impl_->options.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
#ifdef _WIN32
        impl_->session = std::make_unique<Ort::Session>(impl_->env, modelPath.wstring().c_str(), impl_->options);
#else
        impl_->session = std::make_unique<Ort::Session>(impl_->env, modelPath.string().c_str(), impl_->options);
#endif
    } catch (const Ort::Exception& e) {
        throw ModelError(std::string("Could not load the guitar model: ") + e.what());
    }
}

GuitarModel::~GuitarModel() = default;

GuitarRolls GuitarModel::rolls(const std::vector<float>& mono16k, const ProgressFn& progress,
                               const std::atomic<bool>* cancel) {
    // As PianoTranscription.transcribe: pad to whole segments, cut segments with 50 %
    // overlap, and join them keeping the middle half of each (the outer quarters of the
    // first and last segment).
    const size_t padded = std::max<size_t>(1, (mono16k.size() + kSegment - 1) / kSegment) * kSegment;
    std::vector<float> x(padded, 0.f);
    std::copy(mono16k.begin(), mono16k.end(), x.begin());
    std::vector<size_t> starts;
    for (size_t p = 0; p + kSegment <= padded; p += kSegment / 2) starts.push_back(p);
    const int n = static_cast<int>(starts.size());

    GuitarRolls r;
    std::vector<float>* rolls[4] = {&r.onset, &r.offset, &r.frame, &r.velocity};
    auto mem = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
    const size_t P = kGuitarModelPitches;
    for (int b = 0; b < n; b += kBatch) {
        if (cancel && cancel->load()) throw AnalysisCancelled();
        const int m = std::min(kBatch, n - b);
        std::vector<float> batch(static_cast<size_t>(m) * kSegment);
        for (int i = 0; i < m; ++i)
            std::copy_n(x.begin() + static_cast<long>(starts[static_cast<size_t>(b + i)]), kSegment,
                        batch.begin() + static_cast<long>(i) * kSegment);
        const int64_t shape[2] = {m, kSegment};
        auto input = Ort::Value::CreateTensor<float>(mem, batch.data(), batch.size(), shape, 2);
        std::vector<Ort::Value> out;
        try {
            out = impl_->session->Run(Ort::RunOptions{nullptr}, &kInput, &input, 1, kOutputs, 4);
        } catch (const Ort::Exception& e) {
            throw ModelError(std::string("Guitar model failed: ") + e.what());
        }
        const auto oshape = out[0].GetTensorTypeAndShapeInfo().GetShape();
        if (oshape.size() != 3 || oshape[1] != kSegmentFrames || oshape[2] != kGuitarModelPitches)
            throw ModelError("Unexpected guitar model output shape");
        for (int i = 0; i < m; ++i) {
            const int seg = b + i;
            int from = 0, to = kSegmentFrames;  // one segment: keep every frame
            if (n > 1) {
                const int len = kSegmentFrames - 1;  // the extra centred-STFT frame is dropped
                from = seg == 0 ? 0 : len / 4;
                to = seg == n - 1 ? len : len * 3 / 4;
            }
            for (int k = 0; k < 4; ++k) {
                const float* d = out[static_cast<size_t>(k)].GetTensorData<float>() +
                                 static_cast<size_t>(i) * kSegmentFrames * P;
                rolls[k]->insert(rolls[k]->end(), d + static_cast<size_t>(from) * P, d + static_cast<size_t>(to) * P);
            }
        }
        if (progress) progress(static_cast<double>(b + m) / n);
    }
    r.frames = static_cast<int>(r.frame.size() / P);
    return r;
}

// ------------------------------------------------------------------ post-processing

namespace {

// RegressionPostProcessor.get_binarized_output_from_regression for one pitch: a peak
// above the threshold that rises monotonically for `neighbour` frames before and falls
// after; the shift (-0.5..0.5 frames) comes from the slopes on both sides.
void binarize(const std::vector<float>& x, double threshold, int neighbour, std::vector<char>& hit,
              std::vector<float>& shift) {
    const int frames = static_cast<int>(x.size());
    hit.assign(x.size(), 0);
    shift.assign(x.size(), 0.f);
    for (int i = neighbour; i < frames - neighbour; ++i) {
        if (!(x[static_cast<size_t>(i)] > threshold)) continue;
        bool monotonic = true;
        for (int j = 0; j < neighbour && monotonic; ++j) {
            if (x[static_cast<size_t>(i - j)] < x[static_cast<size_t>(i - j - 1)]) monotonic = false;
            if (x[static_cast<size_t>(i + j)] < x[static_cast<size_t>(i + j + 1)]) monotonic = false;
        }
        if (!monotonic) continue;
        hit[static_cast<size_t>(i)] = 1;
        const float prev = x[static_cast<size_t>(i - 1)], cur = x[static_cast<size_t>(i)], next = x[static_cast<size_t>(i + 1)];
        const float denom = prev > next ? cur - next : cur - prev;
        shift[static_cast<size_t>(i)] = denom > 0.f ? (next - prev) / denom / 2.f : 0.f;
    }
}

}  // namespace

std::vector<RawNote> guitarNotes(const GuitarRolls& r, const GuitarDecodingSettings& st) {
    std::vector<RawNote> notes;
    const int F = r.frames;
    if (F < 10) return notes;
    std::vector<float> onset(static_cast<size_t>(F)), offset(static_cast<size_t>(F)), frame(static_cast<size_t>(F)),
        vel(static_cast<size_t>(F));
    std::vector<char> onHit, offHit;
    std::vector<float> onShift, offShift;
    for (int p = 0; p < kGuitarModelPitches; ++p) {
        for (int f = 0; f < F; ++f) {
            onset[static_cast<size_t>(f)] = r.at(r.onset, f, p);
            offset[static_cast<size_t>(f)] = r.at(r.offset, f, p);
            frame[static_cast<size_t>(f)] = r.at(r.frame, f, p);
            vel[static_cast<size_t>(f)] = r.at(r.velocity, f, p);
        }
        binarize(onset, st.onsetThreshold, 2, onHit, onShift);
        binarize(offset, st.offsetThreshold, 4, offHit, offShift);

        // note_detection_with_onset_offset_regress
        auto emit = [&](int bgn, int fin, float offShiftValue) {
            RawNote n;
            n.startS = (bgn + onShift[static_cast<size_t>(bgn)]) / static_cast<double>(kGuitarModelFps);
            n.endS = (fin + offShiftValue) / static_cast<double>(kGuitarModelFps);
            n.pitch = p + kGuitarModelMidiOffset;
            n.amplitude = std::clamp(static_cast<double>(vel[static_cast<size_t>(bgn)]), 0.05, 1.0);
            n.onsetStrength = 0.9;
            // Confidence: how clearly the model saw the onset and the sounding note.
            double sum = 0.0;
            for (int f = bgn; f <= fin; ++f) sum += frame[static_cast<size_t>(f)];
            const double meanFrame = sum / std::max(1, fin - bgn + 1);
            n.confidence = std::clamp(0.5 * onset[static_cast<size_t>(bgn)] + 0.5 * meanFrame, 0.0, 1.0);
            if (n.endS <= n.startS) n.endS = n.startS + 0.05;
            notes.push_back(n);
        };
        std::optional<int> bgn, disappear, offsetAt;
        for (int i = 0; i < F; ++i) {
            if (onHit[static_cast<size_t>(i)]) {
                if (bgn) {  // a new onset while the note still sounds
                    emit(*bgn, std::max(i - 1, 0), 0.f);
                    disappear.reset();
                    offsetAt.reset();
                }
                bgn = i;
            }
            if (bgn && i > *bgn) {
                if (frame[static_cast<size_t>(i)] <= st.frameThreshold && !disappear) disappear = i;
                if (offHit[static_cast<size_t>(i)] && !offsetAt) offsetAt = i;
                if (disappear) {
                    const int fin = offsetAt && *offsetAt - *bgn > *disappear - *offsetAt ? *offsetAt : *disappear;
                    emit(*bgn, fin, offShift[static_cast<size_t>(fin)]);
                    bgn.reset();
                    disappear.reset();
                    offsetAt.reset();
                }
                if (bgn && (i - *bgn >= kMaxNoteFrames || i == F - 1)) {
                    emit(*bgn, i, offShift[static_cast<size_t>(i)]);
                    bgn.reset();
                    disappear.reset();
                    offsetAt.reset();
                }
            }
        }
    }
    std::stable_sort(notes.begin(), notes.end(), [](const RawNote& a, const RawNote& b) { return a.startS < b.startS; });
    return notes;
}

}  // namespace fl
