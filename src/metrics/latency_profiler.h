#pragma once

/// @file latency_profiler.h
/// @brief LatencyProfiler — records latency samples and computes percentiles/histograms.
///
/// Uses a sorted reservoir approach: all samples are stored, then sorted
/// on-demand for percentile computation. For HFT-scale runs (~millions of samples),
/// this is acceptable since reporting happens once at the end.

#include <cstdint>
#include <vector>
#include <string>

/// @brief Histogram bucket definition.
struct HistogramBucket {
    std::string label;      ///< Human-readable label (e.g. "< 100ns")
    uint64_t    lower_ns;   ///< Lower bound (inclusive)
    uint64_t    upper_ns;   ///< Upper bound (exclusive)
    uint64_t    count;      ///< Number of samples in this bucket
    double      percentage; ///< Percentage of total samples
};

class LatencyProfiler {
public:
    /// @brief Construct a profiler with pre-allocated sample capacity.
    /// @param expected_samples Expected number of samples (for reserve).
    explicit LatencyProfiler(size_t expected_samples = 10'000'000);

    /// @brief Record a latency sample in nanoseconds.
    /// @param ns Latency in nanoseconds.
    /// @complexity O(1) amortized (vector push_back).
    void record(uint64_t ns);

    /// @brief Get a percentile value (e.g. 50.0, 95.0, 99.0, 99.9, 99.99).
    /// @param p Percentile (0.0 to 100.0).
    /// @return Latency at that percentile in nanoseconds.
    /// @note Sorts samples on first call; subsequent calls use cached sort.
    uint64_t percentile(double p);

    /// @brief Get the minimum latency sample.
    uint64_t min_latency();

    /// @brief Get the maximum latency sample.
    uint64_t max_latency();

    /// @brief Get the mean latency.
    double mean_latency() const;

    /// @brief Get the total number of samples recorded.
    size_t sample_count() const { return samples_.size(); }

    /// @brief Compute the histogram with predefined buckets.
    /// @return Vector of histogram buckets with counts and percentages.
    std::vector<HistogramBucket> histogram();

    /// @brief Reset all samples.
    void reset();

private:
    /// @brief Ensure samples are sorted (lazy sort).
    void ensure_sorted();

    std::vector<uint64_t> samples_;
    bool                  sorted_ = false;
};
