/// @file latency_profiler.cpp
/// @brief LatencyProfiler implementation.

#include "latency_profiler.h"
#include <algorithm>
#include <numeric>
#include <cmath>

LatencyProfiler::LatencyProfiler(size_t expected_samples) {
    samples_.reserve(expected_samples);
}

void LatencyProfiler::record(uint64_t ns) {
    samples_.push_back(ns);
    sorted_ = false;
}

void LatencyProfiler::ensure_sorted() {
    if (!sorted_ && !samples_.empty()) {
        std::sort(samples_.begin(), samples_.end());
        sorted_ = true;
    }
}

uint64_t LatencyProfiler::percentile(double p) {
    if (samples_.empty()) return 0;
    ensure_sorted();

    double idx = (p / 100.0) * static_cast<double>(samples_.size() - 1);
    size_t lower = static_cast<size_t>(std::floor(idx));
    size_t upper = static_cast<size_t>(std::ceil(idx));

    if (lower == upper || upper >= samples_.size()) {
        return samples_[lower];
    }

    // Linear interpolation
    double frac = idx - static_cast<double>(lower);
    return static_cast<uint64_t>(
        samples_[lower] * (1.0 - frac) + samples_[upper] * frac);
}

uint64_t LatencyProfiler::min_latency() {
    if (samples_.empty()) return 0;
    ensure_sorted();
    return samples_.front();
}

uint64_t LatencyProfiler::max_latency() {
    if (samples_.empty()) return 0;
    ensure_sorted();
    return samples_.back();
}

double LatencyProfiler::mean_latency() const {
    if (samples_.empty()) return 0.0;
    double sum = 0.0;
    for (auto s : samples_) {
        sum += static_cast<double>(s);
    }
    return sum / static_cast<double>(samples_.size());
}

std::vector<HistogramBucket> LatencyProfiler::histogram() {
    // Define the 10 buckets per spec
    std::vector<HistogramBucket> buckets = {
        {"< 100ns",     0,          100,        0, 0.0},
        {"100-200ns",   100,        200,        0, 0.0},
        {"200-500ns",   200,        500,        0, 0.0},
        {"500ns-1us",   500,        1000,       0, 0.0},
        {"1-5us",       1000,       5000,       0, 0.0},
        {"5-10us",      5000,       10000,      0, 0.0},
        {"10-50us",     10000,      50000,      0, 0.0},
        {"50-100us",    50000,      100000,     0, 0.0},
        {"100us-1ms",   100000,     1000000,    0, 0.0},
        {"> 1ms",       1000000,    UINT64_MAX, 0, 0.0}
    };

    for (auto ns : samples_) {
        for (auto& b : buckets) {
            if (ns >= b.lower_ns && ns < b.upper_ns) {
                b.count++;
                break;
            }
        }
    }

    size_t total = samples_.size();
    if (total > 0) {
        for (auto& b : buckets) {
            b.percentage = 100.0 * static_cast<double>(b.count) / static_cast<double>(total);
        }
    }

    return buckets;
}

void LatencyProfiler::reset() {
    samples_.clear();
    sorted_ = false;
}
