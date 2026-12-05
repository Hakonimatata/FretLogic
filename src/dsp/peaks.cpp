#include "dsp/peaks.h"

#include <algorithm>
#include <cmath>

namespace fl {

namespace {
constexpr int kBaseBucket = 32;
constexpr int kLevelFactor = 4;
}  // namespace

WaveformPeaks::WaveformPeaks(std::vector<float> mono, int sampleRate)
    : samples_(std::move(mono)), sampleRate_(sampleRate) {
    for (float v : samples_) absPeak_ = std::max(absPeak_, std::abs(v));
    size_t n = samples_.size() / kBaseBucket;
    if (n == 0) return;
    Level l0{kBaseBucket, std::vector<float>(n), std::vector<float>(n)};
    for (size_t i = 0; i < n; ++i) {
        const auto first = samples_.begin() + static_cast<long>(i * kBaseBucket);
        const auto [mn, mx] = std::minmax_element(first, first + kBaseBucket);
        l0.mins[i] = *mn;
        l0.maxs[i] = *mx;
    }
    levels_.push_back(std::move(l0));
    while (levels_.back().mins.size() >= static_cast<size_t>(kLevelFactor * 2)) {
        const Level& prev = levels_.back();
        const size_t m = prev.mins.size() / kLevelFactor;
        Level next{prev.bucket * kLevelFactor, std::vector<float>(m), std::vector<float>(m)};
        for (size_t i = 0; i < m; ++i) {
            float mn = prev.mins[i * kLevelFactor], mx = prev.maxs[i * kLevelFactor];
            for (int k = 1; k < kLevelFactor; ++k) {
                mn = std::min(mn, prev.mins[i * kLevelFactor + static_cast<size_t>(k)]);
                mx = std::max(mx, prev.maxs[i * kLevelFactor + static_cast<size_t>(k)]);
            }
            next.mins[i] = mn;
            next.maxs[i] = mx;
        }
        levels_.push_back(std::move(next));
    }
}

void WaveformPeaks::columns(double startS, double secondsPerColumn, int nColumns, std::vector<float>& mins,
                            std::vector<float>& maxs) const {
    mins.assign(static_cast<size_t>(std::max(nColumns, 0)), 0.f);
    maxs.assign(static_cast<size_t>(std::max(nColumns, 0)), 0.f);
    const double spc = secondsPerColumn * sampleRate_;
    if (nColumns <= 0 || spc <= 0 || samples_.empty()) return;

    int bucket = 1;
    const std::vector<float>* lmin = &samples_;
    const std::vector<float>* lmax = &samples_;
    for (const Level& l : levels_) {
        if (l.bucket <= spc) {
            bucket = l.bucket;
            lmin = &l.mins;
            lmax = &l.maxs;
        }
    }
    const long count = static_cast<long>(lmin->size());
    const double start = startS * sampleRate_;
    for (int c = 0; c < nColumns; ++c) {
        long a = static_cast<long>(std::floor((start + c * spc) / bucket));
        long b = static_cast<long>(std::ceil((start + (c + 1) * spc) / bucket));  // cover the whole column
        b = std::max(b, a + 1);
        a = std::clamp(a, 0L, count);
        b = std::clamp(b, 0L, count);
        if (b <= a) continue;
        float mn = (*lmin)[static_cast<size_t>(a)], mx = (*lmax)[static_cast<size_t>(a)];
        for (long i = a + 1; i < b; ++i) {
            mn = std::min(mn, (*lmin)[static_cast<size_t>(i)]);
            mx = std::max(mx, (*lmax)[static_cast<size_t>(i)]);
        }
        mins[static_cast<size_t>(c)] = mn;
        maxs[static_cast<size_t>(c)] = mx;
    }
}

}  // namespace fl
