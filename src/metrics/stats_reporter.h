#pragma once

/// @file stats_reporter.h
/// @brief StatsReporter — aggregates all metrics and generates reports.
///
/// Produces three output formats:
///   1. Rich terminal output with box-drawing characters
///   2. Human-readable text file (data/reports/bench_*.txt)
///   3. Machine-readable CSV file (data/reports/bench_*.csv)

#include "latency_profiler.h"
#include <string>
#include <cstdint>

// Forward declare to avoid circular include
class MatchingEngine;

/// @brief Configuration for the stats reporter.
struct ReportConfig {
    std::string symbol;
    std::string date;
    std::string output_path = "data/reports/";
    double      elapsed_seconds = 0.0;
    uint64_t    total_submitted = 0;
    uint64_t    queue_high_watermark = 0;
    double      queue_avg_utilization = 0.0;
    uint64_t    peak_throughput_1s = 0;
};

class StatsReporter {
public:
    StatsReporter() = default;

    /// @brief Print the full benchmark report to terminal.
    /// @param engine The matching engine (for counters).
    /// @param profiler The latency profiler (for percentiles/histogram).
    /// @param config Report configuration.
    void print_terminal_report(const MatchingEngine& engine,
                               LatencyProfiler& profiler,
                               const ReportConfig& config);

    /// @brief Write metrics to a CSV file for tracking across builds.
    /// @param engine The matching engine.
    /// @param profiler The latency profiler.
    /// @param config Report configuration.
    /// @return Path to the written CSV file.
    std::string write_csv_report(const MatchingEngine& engine,
                                  LatencyProfiler& profiler,
                                  const ReportConfig& config);

    /// @brief Write a human-readable text report to file.
    /// @param engine The matching engine.
    /// @param profiler The latency profiler.
    /// @param config Report configuration.
    /// @return Path to the written text file.
    std::string write_text_report(const MatchingEngine& engine,
                                   LatencyProfiler& profiler,
                                   const ReportConfig& config);

    /// @brief Format a number with thousands separators.
    static std::string format_number(uint64_t n);

private:

    /// @brief Generate a bar string for histogram display.
    static std::string bar(double percentage, int max_width = 20);

    /// @brief Get current timestamp string for filenames.
    static std::string timestamp_string();
};
