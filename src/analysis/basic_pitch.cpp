#include "core/paths.h"
#include "analysis/basic_pitch.h"

#include <onnxruntime_cxx_api.h>

#include <algorithm>
#include <cmath>
#include <numeric>

namespace fl {

namespace {
constexpr int kHop = 256;
constexpr int kWindow = kBasicPitchSampleRate * 2 - kHop;  // 43844
constexpr int kFramesPerWindow = 172;
constexpr int kOverlapFrames = 30;
constexpr int kOverlapSamples = kOverlapFrames * kHop;
constexpr int kHopSamples = kWindow - kOverlapSamples;
constexpr int kBatch = 8;
}  // namespace

struct BasicPitchModel::Impl {
    Ort::Env env{ORT_LOGGING_LEVEL_ERROR, "fretlogic"};
    Ort::SessionOptions options;
    std::unique_ptr<Ort::Session> session;
};

BasicPitchModel::BasicPitchModel(const std::filesystem::path& modelPath) : impl_(std::make_unique<Impl>()) {
    if (!std::filesystem::exists(modelPath))
        throw ModelError("Transcription model not found: " + pathToUtf8(modelPath));
    try {
        impl_->options.SetIntraOpNumThreads(0);
        impl_->options.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
#ifdef _WIN32
        impl_->session = std::make_unique<Ort::Session>(impl_->env, modelPath.wstring().c_str(), impl_->options);
#else
        impl_->session = std::make_unique<Ort::Session>(impl_->env, modelPath.string().c_str(), impl_->options);
#endif
    } catch (const Ort::Exception& e) {
        throw ModelError(std::string("Could not load transcription model: ") + e.what());
    }
}

BasicPitchModel::~BasicPitchModel() = default;

int Activations::frameAt(double t) const {
    return static_cast<int>(std::lower_bound(times.begin(), times.end(), t) - times.begin());
}

namespace {

// Window k of activations() starts at padded sample k * kHopSamples, where the padded
// signal is kOverlapSamples / 2 zeros followed by the audio.
long windowStart(size_t k) { return static_cast<long>(k) * kHopSamples - kOverlapSamples / 2; }

void fillWindow(const std::vector<float>& mono, long start, float* dst) {
    for (long i = 0; i < kWindow; ++i) {
        const long src = start + i;
        dst[i] = src >= 0 && src < static_cast<long>(mono.size()) ? mono[static_cast<size_t>(src)] : 0.f;
    }
}

}  // namespace

void BasicPitchModel::runWindows(const std::vector<float>& mono22k, const std::vector<size_t>& windows,
                                 double endTime, Activations& a, const ProgressFn& progress,
                                 const std::atomic<bool>* cancel) {
    const int trim = kOverlapFrames / 2;
    const int keep = kFramesPerWindow - 2 * trim;
    auto mem = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
    const char* inName = "serving_default_input_2:0";
    const char* outNames[3] = {"StatefulPartitionedCall:1", "StatefulPartitionedCall:2", "StatefulPartitionedCall:0"};

    for (size_t b = 0; b < windows.size(); b += kBatch) {
        if (cancel && cancel->load()) throw AnalysisCancelled();
        const size_t n = std::min<size_t>(kBatch, windows.size() - b);
        std::vector<float> batch(n * kWindow, 0.f);
        for (size_t i = 0; i < n; ++i) fillWindow(mono22k, windowStart(windows[b + i]), batch.data() + i * kWindow);
        const int64_t shape[3] = {static_cast<int64_t>(n), kWindow, 1};
        auto input = Ort::Value::CreateTensor<float>(mem, batch.data(), batch.size(), shape, 3);
        std::vector<Ort::Value> out;
        try {
            out = impl_->session->Run(Ort::RunOptions{nullptr}, &inName, &input, 1, outNames, 3);
        } catch (const Ort::Exception& e) {
            throw ModelError(std::string("Transcription model failed: ") + e.what());
        }
        const float* note = out[0].GetTensorData<float>();
        const float* onset = out[1].GetTensorData<float>();
        const float* contour = out[2].GetTensorData<float>();
        if (out[2].GetTensorTypeAndShapeInfo().GetShape().back() != kBasicPitchContourBins)
            throw ModelError("Unexpected transcription model output shape");
        for (size_t i = 0; i < n; ++i) {
            const long s = windowStart(windows[b + i]);
            for (int j = trim; j < trim + keep; ++j) {
                // Frame j of a window is centred on sample s + j*hop of the audio.
                const double t = (static_cast<double>(s) + j * kHop) / kBasicPitchSampleRate;
                if (t >= endTime) break;
                a.times.push_back(t);
                const size_t off = (i * kFramesPerWindow + static_cast<size_t>(j)) * kBasicPitchPitches;
                a.note.insert(a.note.end(), note + off, note + off + kBasicPitchPitches);
                a.onset.insert(a.onset.end(), onset + off, onset + off + kBasicPitchPitches);
                const size_t coff = (i * kFramesPerWindow + static_cast<size_t>(j)) * kBasicPitchContourBins;
                a.contour.insert(a.contour.end(), contour + coff, contour + coff + kBasicPitchContourBins);
            }
        }
        if (progress) progress(static_cast<double>(b + n) / static_cast<double>(windows.size()));
    }
    a.frames = static_cast<int>(a.times.size());
}

Activations BasicPitchModel::activations(const std::vector<float>& mono22k, const ProgressFn& progress,
                                         const std::atomic<bool>* cancel) {
    const size_t padded = mono22k.size() + kOverlapSamples / 2;
    std::vector<size_t> windows;
    for (size_t k = 0; k == 0 || k * kHopSamples < padded; ++k) windows.push_back(k);
    Activations a;
    runWindows(mono22k, windows, static_cast<double>(mono22k.size()) / kBasicPitchSampleRate, a, progress, cancel);
    return a;
}

size_t BasicPitchModel::appendWindows(const std::vector<float>& mono22k, size_t firstWindow, Activations& acts,
                                      Activations* partial) {
    std::vector<size_t> full;
    size_t k = firstWindow;
    // A window is complete when the audio reaches its end.
    for (; windowStart(k) + kWindow <= static_cast<long>(mono22k.size()); ++k) full.push_back(k);
    const double endTime = static_cast<double>(mono22k.size()) / kBasicPitchSampleRate;
    if (!full.empty()) runWindows(mono22k, full, 1e300, acts);
    if (partial) {
        *partial = Activations{};
        if (windowStart(k) < static_cast<long>(mono22k.size())) runWindows(mono22k, {k}, endTime, *partial);
    }
    return k;
}

// ------------------------------------------------------------------ decoding

namespace {

struct Mat {
    int rows, cols;
    std::vector<double> v;
    double& at(int r, int c) { return v[static_cast<size_t>(r) * static_cast<size_t>(cols) + static_cast<size_t>(c)]; }
    double at(int r, int c) const { return v[static_cast<size_t>(r) * static_cast<size_t>(cols) + static_cast<size_t>(c)]; }
};

RawNote makeNote(const Activations& acts, const Mat& frames, int start, int end, int f, double onset) {
    const int endIdx = std::min(end, acts.frames - 1);
    double sum = 0;
    for (int i = start; i < end; ++i) sum += frames.at(i, f);
    return RawNote{acts.times[static_cast<size_t>(start)], acts.times[static_cast<size_t>(endIdx)],
                   f + kBasicPitchMidiOffset, sum / std::max(1, end - start), onset};
}

}  // namespace

std::vector<RawNote> decodeNotes(const Activations& acts, const DecodingSettings& st) {
    const int nFrames = acts.frames;
    if (nFrames < 3) return {};
    const int P = kBasicPitchPitches;
    Mat frames{nFrames, P, std::vector<double>(acts.note.begin(), acts.note.end())};
    Mat onsets{nFrames, P, std::vector<double>(acts.onset.begin(), acts.onset.end())};
    std::vector<double> dt(static_cast<size_t>(nFrames - 1));
    for (int i = 1; i < nFrames; ++i) dt[static_cast<size_t>(i - 1)] = acts.times[static_cast<size_t>(i)] - acts.times[static_cast<size_t>(i - 1)];
    std::nth_element(dt.begin(), dt.begin() + static_cast<long>(dt.size() / 2), dt.end());
    const double frameS = dt[dt.size() / 2];
    const int minLen = static_cast<int>(std::lround(st.minNoteMs / 1000.0 / frameS));

    const int lo = std::clamp(st.minPitch - kBasicPitchMidiOffset, 0, P);
    const int hi = std::clamp(st.maxPitch - kBasicPitchMidiOffset + 1, 0, P);
    for (int i = 0; i < nFrames; ++i)
        for (int f = 0; f < P; ++f)
            if (f < lo || f >= hi) frames.at(i, f) = onsets.at(i, f) = 0;

    if (st.inferOnsets) {
        // Onsets inferred from large increases in frame activation (n_diff = 2).
        Mat diff{nFrames, P, std::vector<double>(frames.v.size(), 0.0)};
        double maxDiff = 0, maxOnset = 0;
        for (int i = 0; i < nFrames; ++i)
            for (int f = 0; f < P; ++f) {
                double d = 1e9;
                for (int n = 1; n <= 2; ++n) {
                    const double prev = i - n >= 0 ? frames.at(i - n, f) : 0.0;
                    d = std::min(d, frames.at(i, f) - prev);
                }
                d = (i < 2 || d < 0) ? 0.0 : d;
                diff.at(i, f) = d;
                maxDiff = std::max(maxDiff, d);
                maxOnset = std::max(maxOnset, onsets.at(i, f));
            }
        if (maxDiff > 0)
            for (size_t k = 0; k < onsets.v.size(); ++k) onsets.v[k] = std::max(onsets.v[k], maxOnset * diff.v[k] / maxDiff);
    }

    struct Peak { int t, f; };
    std::vector<Peak> peaks;
    for (int f = 0; f < P; ++f)
        for (int i = 1; i < nFrames - 1; ++i) {
            const double v = onsets.at(i, f);
            if (v >= st.onsetThreshold && v > onsets.at(i - 1, f) && v > onsets.at(i + 1, f)) peaks.push_back({i, f});
        }
    std::stable_sort(peaks.begin(), peaks.end(), [](const Peak& a, const Peak& b) { return a.t > b.t; });

    Mat remaining = frames;
    std::vector<RawNote> notes;
    auto clearNeighbours = [&](int i, int f) {
        remaining.at(i, f) = 0;
        if (f < P - 1) remaining.at(i, f + 1) = 0;
        if (f > 0) remaining.at(i, f - 1) = 0;
    };
    std::vector<Peak> soft;  // peaks too weak in the frames for the first pass
    auto trace = [&](int t0, int f, double thr) {
        int i = t0 + 1, k = 0;
        while (i < nFrames - 1 && k < st.energyTolerance) {
            k = remaining.at(i, f) < thr ? k + 1 : 0;
            ++i;
        }
        return i - k;
    };
    for (const Peak& pk : peaks) {
        const int t0 = pk.t, f = pk.f;
        if (t0 >= nFrames - 1) continue;
        const int i = trace(t0, f, st.frameThreshold);
        if (i - t0 <= minLen) {
            soft.push_back(pk);
            continue;
        }
        for (int j = t0; j < i; ++j) clearNeighbours(j, f);
        notes.push_back(makeNote(acts, frames, t0, i, f, onsets.at(t0, f)));
    }
    if (st.softFrameThreshold > 0 && st.softFrameThreshold < st.frameThreshold) {
        const double needOnset = st.softOnsetThreshold > 0 ? st.softOnsetThreshold : st.onsetThreshold;
        for (const Peak& pk : soft) {
            const int t0 = pk.t, f = pk.f;
            if (onsets.at(t0, f) < needOnset) continue;
            if (remaining.at(t0 + 1, f) <= 0) continue;  // inside a note already decoded
            const int i = trace(t0, f, st.softFrameThreshold);
            if (i - t0 <= minLen) continue;
            for (int j = t0; j < i; ++j) clearNeighbours(j, f);
            notes.push_back(makeNote(acts, frames, t0, i, f, onsets.at(t0, f)));
            notes.back().soft = true;
        }
    }

    if (st.melodiaTrick) {
        // Cells are only ever zeroed, so visiting the above-threshold cells in
        // descending order of their original value equals repeated argmax.
        std::vector<long> order;
        for (size_t k = 0; k < remaining.v.size(); ++k)
            if (remaining.v[k] > st.frameThreshold) order.push_back(static_cast<long>(k));
        std::stable_sort(order.begin(), order.end(),
                         [&](long a, long b) { return remaining.v[static_cast<size_t>(a)] > remaining.v[static_cast<size_t>(b)]; });
        for (const long idx : order) {
            if (remaining.v[static_cast<size_t>(idx)] <= st.frameThreshold) continue;
            const int iMid = static_cast<int>(idx / P), f = static_cast<int>(idx % P);
            remaining.at(iMid, f) = 0;
            int i = iMid + 1, k = 0;
            while (i < nFrames - 1 && k < st.energyTolerance) {
                k = remaining.at(i, f) < st.frameThreshold ? k + 1 : 0;
                clearNeighbours(i, f);
                ++i;
            }
            const int iEnd = i - 1 - k;
            i = iMid - 1;
            k = 0;
            while (i > 0 && k < st.energyTolerance) {
                k = remaining.at(i, f) < st.frameThreshold ? k + 1 : 0;
                clearNeighbours(i, f);
                --i;
            }
            const int iStart = i + 1 + k;
            if (iEnd - iStart <= minLen) continue;
            notes.push_back(makeNote(acts, frames, iStart, iEnd, f, 0.0));
        }
    }
    std::sort(notes.begin(), notes.end(), [](const RawNote& a, const RawNote& b) {
        return a.startS != b.startS ? a.startS < b.startS : a.pitch < b.pitch;
    });
    return notes;
}

}  // namespace fl
