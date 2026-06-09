/// @file stats_reporter.cpp
/// @brief StatsReporter implementation — terminal, CSV, and text reports.

#include "stats_reporter.h"
#include "../core/matching_engine.h"
#include <cstdio>
#include <ctime>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <filesystem>

namespace fs = std::filesystem;

// ─── Utility Helpers ────────────────────────────────────────────────────────

std::string StatsReporter::format_number(uint64_t n) {
    std::string s = std::to_string(n);
    int insert_pos = static_cast<int>(s.length()) - 3;
    while (insert_pos > 0) {
        s.insert(insert_pos, ",");
        insert_pos -= 3;
    }
    return s;
}

std::string StatsReporter::bar(double percentage, int max_width) {
    int filled = static_cast<int>(percentage / 100.0 * max_width);
    if (filled < 0) filled = 0;
    if (filled > max_width) filled = max_width;
    return std::string(filled, '#');
}

std::string StatsReporter::timestamp_string() {
    auto now = std::time(nullptr);
    char buf[64];
    std::strftime(buf, sizeof(buf), "%Y%m%d_%H%M%S", std::localtime(&now));
    return std::string(buf);
}

// ─── Terminal Report ────────────────────────────────────────────────────────

void StatsReporter::print_terminal_report(const MatchingEngine& engine,
                                           LatencyProfiler& profiler,
                                           const ReportConfig& config) {
    // Header
    std::printf("\n");
    std::printf("======================================================================\n");
    std::printf("          ORDER BOOK ENGINE -- BENCHMARK REPORT\n");
    std::printf("          Symbol: %s | Date: %s\n",
                config.symbol.c_str(), config.date.c_str());
    std::printf("======================================================================\n");

    // ─── Latency Section ────────────────────────────────────────────────
    std::printf("\n--- LATENCY (Engine Core Processing) ---\n");
    if (profiler.sample_count() > 0) {
        std::printf("  P50   : %10s ns\n", format_number(profiler.percentile(50.0)).c_str());
        std::printf("  P95   : %10s ns\n", format_number(profiler.percentile(95.0)).c_str());
        std::printf("  P99   : %10s ns\n", format_number(profiler.percentile(99.0)).c_str());
        std::printf("  P999  : %10s ns\n", format_number(profiler.percentile(99.9)).c_str());
        std::printf("  P9999 : %10s ns\n", format_number(profiler.percentile(99.99)).c_str());
        std::printf("  MAX   : %10s ns\n", format_number(profiler.max_latency()).c_str());
        std::printf("  MIN   : %10s ns\n", format_number(profiler.min_latency()).c_str());
        std::printf("  MEAN  : %10.1f ns\n", profiler.mean_latency());
    } else {
        std::printf("  (no samples recorded)\n");
    }

    // ─── Histogram Section ──────────────────────────────────────────────
    std::printf("\n--- LATENCY HISTOGRAM ---\n");
    auto buckets = profiler.histogram();
    for (auto& b : buckets) {
        std::printf("  %-12s : %-20s %6.1f%%  (%s)\n",
                    b.label.c_str(),
                    bar(b.percentage).c_str(),
                    b.percentage,
                    format_number(b.count).c_str());
    }

    // ─── Throughput Section ─────────────────────────────────────────────
    std::printf("\n--- THROUGHPUT ---\n");
    uint64_t processed = engine.get_orders_processed();
    double elapsed = config.elapsed_seconds;
    double sustained = (elapsed > 0) ? processed / elapsed : 0;
    uint64_t trades = engine.trade_log().size();
    double trade_rate = (elapsed > 0) ? trades / elapsed : 0;

    std::printf("  Total orders submitted  : %s\n", format_number(config.total_submitted).c_str());
    std::printf("  Total orders processed  : %s\n", format_number(processed).c_str());
    std::printf("  Total wall-clock time   : %.3f sec\n", elapsed);
    std::printf("  Sustained throughput    : %s orders/sec\n", format_number(static_cast<uint64_t>(sustained)).c_str());
    if (config.peak_throughput_1s > 0) {
        std::printf("  Peak throughput (1s)    : %s orders/sec\n", format_number(config.peak_throughput_1s).c_str());
    }
    std::printf("  Trades executed         : %s\n", format_number(trades).c_str());
    std::printf("  Trade rate              : %s trades/sec\n", format_number(static_cast<uint64_t>(trade_rate)).c_str());
    std::printf("  Total volume traded     : %s\n", format_number(engine.get_total_volume()).c_str());
    if (config.queue_high_watermark > 0) {
        std::printf("  Queue high watermark    : %s\n", format_number(config.queue_high_watermark).c_str());
        std::printf("  Queue avg utilization   : %.1f%%\n", config.queue_avg_utilization * 100.0);
    }

    // ─── Matching Accuracy Section ──────────────────────────────────────
    std::printf("\n--- MATCHING ACCURACY ---\n");
    auto print_pct = [&](const char* label, uint64_t count) {
        double pct = (processed > 0)
            ? 100.0 * count / processed : 0.0;
        std::printf("  %-24s: %10s  (%5.2f%%)\n",
                    label, format_number(count).c_str(), pct);
    };

    print_pct("Full fills", engine.get_orders_matched());
    print_pct("Partial fills", engine.get_orders_partial());
    print_pct("Resting orders", engine.get_orders_resting());
    print_pct("Cancellations", engine.get_orders_cancelled());

    std::printf("\n  Invariant violations:\n");
    auto print_violation = [](const char* label, uint64_t count) {
        const char* status = (count == 0) ? "OK" : "FAIL";
        std::printf("    %-24s: %8s  %s\n",
                    label, StatsReporter::format_number(count).c_str(), status);
    };

    print_violation("Price violations", engine.get_price_violations());
    print_violation("Time violations", engine.get_time_violations());
    print_violation("Quantity mismatches", engine.get_qty_mismatches());
    print_violation("Crossed book events", engine.get_crossed_book_events());

    // ─── Book Health Section ────────────────────────────────────────────
    std::printf("\n--- BOOK HEALTH (final state) ---\n");
    std::printf("  Bid levels              : %zu\n", engine.book().bid_levels());
    std::printf("  Ask levels              : %zu\n", engine.book().ask_levels());
    std::printf("  Total resting orders    : %zu\n", engine.book().total_orders());

    if (!engine.book().bids_empty() && !engine.book().asks_empty()) {
        Price spread = engine.book().best_ask() - engine.book().best_bid();
        std::printf("  Current spread          : $%.4f (%s ticks)\n",
                    to_double(spread), format_number(spread).c_str());
        std::printf("  Best bid                : $%s\n",
                    price_to_string(engine.book().best_bid()).c_str());
        std::printf("  Best ask                : $%s\n",
                    price_to_string(engine.book().best_ask()).c_str());
    }

    std::printf("\n======================================================================\n\n");
}

// ─── CSV Report ─────────────────────────────────────────────────────────────

std::string StatsReporter::write_csv_report(const MatchingEngine& engine,
                                             LatencyProfiler& profiler,
                                             const ReportConfig& config) {
    fs::create_directories(config.output_path);

    std::string filename = config.output_path + "bench_" + timestamp_string() + ".csv";
    std::ofstream out(filename);
    if (!out.is_open()) {
        std::fprintf(stderr, "[ERROR] Cannot open %s for writing\n", filename.c_str());
        return "";
    }

    out << "metric,value,unit\n";

    uint64_t processed = engine.get_orders_processed();
    double elapsed = config.elapsed_seconds;
    double sustained = (elapsed > 0) ? processed / elapsed : 0;

    if (profiler.sample_count() > 0) {
        out << "p50_latency_ns," << profiler.percentile(50.0) << ",ns\n";
        out << "p95_latency_ns," << profiler.percentile(95.0) << ",ns\n";
        out << "p99_latency_ns," << profiler.percentile(99.0) << ",ns\n";
        out << "p999_latency_ns," << profiler.percentile(99.9) << ",ns\n";
        out << "p9999_latency_ns," << profiler.percentile(99.99) << ",ns\n";
        out << "max_latency_ns," << profiler.max_latency() << ",ns\n";
        out << "min_latency_ns," << profiler.min_latency() << ",ns\n";
        out << "mean_latency_ns," << std::fixed << std::setprecision(1) << profiler.mean_latency() << ",ns\n";
    }

    out << "total_orders_submitted," << config.total_submitted << ",count\n";
    out << "total_orders_processed," << processed << ",count\n";
    out << "elapsed_seconds," << std::fixed << std::setprecision(3) << elapsed << ",seconds\n";
    out << "sustained_throughput," << static_cast<uint64_t>(sustained) << ",orders/sec\n";
    out << "trades_executed," << engine.trade_log().size() << ",count\n";
    out << "total_volume," << engine.get_total_volume() << ",count\n";
    out << "full_fills," << engine.get_orders_matched() << ",count\n";
    out << "partial_fills," << engine.get_orders_partial() << ",count\n";
    out << "resting_orders," << engine.get_orders_resting() << ",count\n";
    out << "cancellations," << engine.get_orders_cancelled() << ",count\n";
    out << "price_violations," << engine.get_price_violations() << ",count\n";
    out << "time_violations," << engine.get_time_violations() << ",count\n";
    out << "qty_mismatches," << engine.get_qty_mismatches() << ",count\n";
    out << "crossed_book_events," << engine.get_crossed_book_events() << ",count\n";

    out.close();
    std::printf("[REPORT] CSV saved to: %s\n", filename.c_str());
    return filename;
}

// ─── Text Report ────────────────────────────────────────────────────────────

std::string StatsReporter::write_text_report(const MatchingEngine& engine,
                                              LatencyProfiler& profiler,
                                              const ReportConfig& config) {
    fs::create_directories(config.output_path);

    std::string filename = config.output_path + "bench_" + timestamp_string() + ".txt";

    // Redirect stdout to file temporarily by capturing the report
    std::ofstream out(filename);
    if (!out.is_open()) {
        std::fprintf(stderr, "[ERROR] Cannot open %s for writing\n", filename.c_str());
        return "";
    }

    uint64_t processed = engine.get_orders_processed();
    double elapsed = config.elapsed_seconds;
    double sustained = (elapsed > 0) ? processed / elapsed : 0;

    out << "ORDER BOOK ENGINE -- BENCHMARK REPORT\n";
    out << "Symbol: " << config.symbol << " | Date: " << config.date << "\n";
    out << "============================================================\n\n";

    if (profiler.sample_count() > 0) {
        out << "LATENCY:\n";
        out << "  P50   : " << format_number(profiler.percentile(50.0)) << " ns\n";
        out << "  P95   : " << format_number(profiler.percentile(95.0)) << " ns\n";
        out << "  P99   : " << format_number(profiler.percentile(99.0)) << " ns\n";
        out << "  P999  : " << format_number(profiler.percentile(99.9)) << " ns\n";
        out << "  P9999 : " << format_number(profiler.percentile(99.99)) << " ns\n";
        out << "  MAX   : " << format_number(profiler.max_latency()) << " ns\n\n";
    }

    out << "THROUGHPUT:\n";
    out << "  Orders processed : " << format_number(processed) << "\n";
    out << "  Elapsed time     : " << std::fixed << std::setprecision(3) << elapsed << " sec\n";
    out << "  Throughput       : " << format_number(static_cast<uint64_t>(sustained)) << " orders/sec\n";
    out << "  Trades           : " << format_number(static_cast<uint64_t>(engine.trade_log().size())) << "\n\n";

    out << "ACCURACY:\n";
    out << "  Price violations      : " << engine.get_price_violations() << "\n";
    out << "  Time violations       : " << engine.get_time_violations() << "\n";
    out << "  Quantity mismatches   : " << engine.get_qty_mismatches() << "\n";
    out << "  Crossed book events   : " << engine.get_crossed_book_events() << "\n";

    out.close();
    std::printf("[REPORT] Text saved to: %s\n", filename.c_str());
    return filename;
}
