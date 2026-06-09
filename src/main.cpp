/// @file main.cpp
/// @brief Entry point for the Order Book Engine.
///
/// Wires all components together:
///   1. Load config from config/config.json
///   2. Calibrate RDTSC
///   3. Fetch or load market data
///   4. Parse into Order objects
///   5. Launch feed thread (MarketReplayer → SPSC queue)
///   6. Launch engine thread (SPSC queue → MatchingEngine)
///   7. Wait for completion
///   8. Print benchmark report + save to files

#include "core/order.h"
#include "core/matching_engine.h"
#include "data/alpaca_fetcher.h"
#include "data/fyers_fetcher.h"
#include "data/data_parser.h"
#include "data/order_generator.h"
#include "transport/spsc_queue.h"
#include "replay/market_replayer.h"
#include "metrics/rdtsc.h"
#include "metrics/latency_profiler.h"
#include "metrics/stats_reporter.h"
#include "../include/nlohmann/json.hpp"

#include <iostream>
#include <fstream>
#include <thread>
#include <chrono>
#include <cstdio>
#include <string>
#include <filesystem>
#include <cstring>
#include <atomic>
#include <immintrin.h>

namespace fs = std::filesystem;
using json = nlohmann::json;

// ─── Configuration ──────────────────────────────────────────────────────────

struct EngineConfig {
    // Data provider: "fyers" or "alpaca"
    std::string provider = "fyers";

    // Fyers API
    std::string fyers_client_id;
    std::string fyers_access_token;
    std::string fyers_base_url = "https://api-t1.fyers.in";
    std::string fyers_resolution = "1";   // 1-min candles by default

    // Alpaca API (kept as fallback)
    std::string api_key;
    std::string api_secret;
    std::string base_url = "https://data.alpaca.markets";

    // Data
    std::string symbol    = "NSE:RELIANCE-EQ";
    std::string start     = "2024-01-15";
    std::string end       = "2024-01-15";
    std::string feed      = "sip";
    bool        use_cache = true;
    std::string cache_path;

    // Replay
    std::string mode      = "fast";
    double      speed     = 100.0;

    // Metrics
    bool        enable_profiler = true;
    std::string report_path     = "data/reports/";

    // Engine
    bool        verify_invariants = true;
    bool        log_trades        = true;

    // Mode flags
    bool        use_synthetic     = false;
    bool        run_validation    = false;
    size_t      synthetic_count   = 1'000'000;
};

EngineConfig load_config(const std::string& path) {
    EngineConfig config;

    std::ifstream f(path);
    if (!f.is_open()) {
        std::printf("[CONFIG] Cannot open %s — using defaults\n", path.c_str());
        config.use_synthetic = true;
        return config;
    }

    json j = json::parse(f);

    // Provider selection
    config.provider = j.value("provider", "fyers");

    // Fyers
    if (j.contains("fyers")) {
        auto& fy = j["fyers"];
        config.fyers_client_id    = fy.value("client_id", "");
        config.fyers_access_token = fy.value("access_token", "");
        config.fyers_base_url     = fy.value("base_url", "https://api-t1.fyers.in");
        config.fyers_resolution   = fy.value("resolution", "1");
    }

    // Alpaca (fallback)
    if (j.contains("alpaca")) {
        auto& a = j["alpaca"];
        config.api_key    = a.value("api_key", "");
        config.api_secret = a.value("api_secret", "");
        config.base_url   = a.value("base_url", "https://data.alpaca.markets");
    }

    // Data
    if (j.contains("data")) {
        auto& d = j["data"];
        config.symbol     = d.value("symbol", "NSE:RELIANCE-EQ");
        config.start      = d.value("start", "2024-01-15");
        config.end        = d.value("end", "2024-01-15");
        config.feed       = d.value("feed", "sip");
        config.use_cache  = d.value("use_cache", true);
        config.cache_path = d.value("cache_path", "");
    }

    // Replay
    if (j.contains("replay")) {
        auto& r = j["replay"];
        config.mode  = r.value("mode", "fast");
        config.speed = r.value("speed", 100.0);
    }

    // Metrics
    if (j.contains("metrics")) {
        auto& m = j["metrics"];
        config.enable_profiler = m.value("enable_latency_profiler", true);
        config.report_path     = m.value("report_output_path", "data/reports/");
    }

    // Engine
    if (j.contains("engine")) {
        auto& e = j["engine"];
        config.verify_invariants = e.value("verify_invariants", true);
        config.log_trades        = e.value("log_trades", true);
    }

    // Check credentials based on provider
    if (config.provider == "fyers") {
        if (config.fyers_client_id.empty() || config.fyers_access_token.empty() ||
            config.fyers_access_token.find("XXXX") != std::string::npos) {
            std::printf("[CONFIG] No valid Fyers credentials — falling back to synthetic data\n");
            config.use_synthetic = true;
        }
    } else if (config.provider == "alpaca") {
        if (config.api_key.empty() || config.api_key.find("XXXX") != std::string::npos) {
            std::printf("[CONFIG] No valid Alpaca API keys — falling back to synthetic data\n");
            config.use_synthetic = true;
        }
    }

    return config;
}

// ─── Main ───────────────────────────────────────────────────────────────────

int main(int argc, char* argv[]) {
    std::printf("\n");
    std::printf("================================================================\n");
    std::printf("   ORDER BOOK ENGINE v1.0 — High-Performance LOB Simulator\n");
    std::printf("================================================================\n\n");

    // ─── Parse command-line arguments ───────────────────────────────────
    std::string config_path = "config/config.json";
    bool benchmark_mode = false;
    bool validation_mode = false;
    bool synthetic_mode = false;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--config" && i + 1 < argc) {
            config_path = argv[++i];
        } else if (arg == "--benchmark") {
            benchmark_mode = true;
        } else if (arg == "--validate") {
            validation_mode = true;
        } else if (arg == "--synthetic") {
            synthetic_mode = true;
        } else if (arg == "--help") {
            std::printf("Usage: order_book_engine [OPTIONS]\n\n");
            std::printf("Options:\n");
            std::printf("  --config PATH    Config file path (default: config/config.json)\n");
            std::printf("  --benchmark      Max throughput mode (no timing delays)\n");
            std::printf("  --validate       Run validation dataset\n");
            std::printf("  --synthetic      Use synthetic data (no API required)\n");
            std::printf("  --help           Show this help\n");
            return 0;
        }
    }

    // ─── Load Configuration ─────────────────────────────────────────────
    EngineConfig config = load_config(config_path);
    if (synthetic_mode) config.use_synthetic = true;
    if (validation_mode) config.run_validation = true;
    if (benchmark_mode) {
        config.speed = 0.0;  // Max throughput
        config.mode = "max";
    }

    // ─── Calibrate RDTSC ────────────────────────────────────────────────
    std::printf("[INIT]   Calibrating RDTSC...\n");
    uint64_t cal = calibrate_ns_per_cycle();
    std::printf("[INIT]   RDTSC calibrated: %.3f ns/cycle (factor=%lu)\n",
                static_cast<double>(cal) / 1000.0, cal);

    // ─── Acquire Data ───────────────────────────────────────────────────
    std::vector<Order> orders;

    if (config.run_validation) {
        // ─── Validation Mode ────────────────────────────────────────────
        std::printf("[DATA]   Generating validation dataset (20 orders)...\n");
        orders = SyntheticOrderGenerator::generate_validation_set();
        config.symbol = "TEST";
        config.speed = 0.0;  // Run as fast as possible for validation

    } else if (config.use_synthetic) {
        // ─── Synthetic Mode ─────────────────────────────────────────────
        std::printf("[DATA]   Generating %zu synthetic orders...\n",
                    config.synthetic_count);

        SyntheticOrderGenerator::Config gen_config;
        gen_config.num_orders = config.synthetic_count;
        gen_config.base_price = 182.35;
        gen_config.symbol     = config.symbol;

        SyntheticOrderGenerator generator(gen_config);
        orders = generator.generate();

    } else {
        // ─── Real Data from API ─────────────────────────────────────────
        DataParser parser;

        // Try loading from cache first
        if (config.use_cache && !config.cache_path.empty() &&
            fs::exists(config.cache_path)) {
            std::printf("[DATA]   Loading cached data from %s...\n",
                        config.cache_path.c_str());

            std::string json_str = DataParser::load_from_file(config.cache_path);

            // Parse based on provider format
            if (config.provider == "fyers") {
                orders = parser.parse_fyers_candle_json(json_str, config.symbol);
            } else {
                orders = parser.parse_quote_json(json_str);
            }

        } else if (config.provider == "fyers") {
            // ─── Fyers API ──────────────────────────────────────────────
            std::printf("[DATA]   Fetching %s candles from Fyers API...\n",
                        config.symbol.c_str());

            FyersFetcher fetcher(config.fyers_client_id,
                                config.fyers_access_token,
                                config.fyers_base_url);

            std::printf("[DATA]   Testing Fyers connection...\n");
            if (!fetcher.test_connection()) {
                std::fprintf(stderr, "[ERROR]  Fyers API connection failed! "
                             "Check your access_token or use --synthetic mode.\n");
                return 1;
            }
            std::printf("[DATA]   Fyers connection OK.\n");

            // Fetch candles
            std::string json_str = fetcher.fetch_history(
                config.symbol, config.fyers_resolution,
                config.start, config.end);

            orders = parser.parse_fyers_candle_json(json_str, config.symbol);

            // Cache to disk
            if (config.use_cache && !config.cache_path.empty()) {
                fs::create_directories(fs::path(config.cache_path).parent_path());
                std::ofstream cache_out(config.cache_path);
                cache_out << json_str;
                cache_out.close();
                std::printf("[DATA]   Cached to %s\n", config.cache_path.c_str());
            }

        } else {
            // ─── Alpaca API (fallback) ──────────────────────────────────
            std::printf("[DATA]   Fetching %s quotes from Alpaca API...\n",
                        config.symbol.c_str());

            AlpacaFetcher fetcher(config.api_key, config.api_secret, config.base_url);

            std::printf("[DATA]   Testing API connection...\n");
            if (!fetcher.test_connection()) {
                std::fprintf(stderr, "[ERROR]  API connection failed! "
                             "Check your keys or use --synthetic mode.\n");
                return 1;
            }
            std::printf("[DATA]   API connection OK.\n");

            std::string json_str = fetcher.fetch_quotes(
                config.symbol, config.start, config.end, config.feed);

            orders = parser.parse_quote_json(json_str);

            if (config.use_cache && !config.cache_path.empty()) {
                fs::create_directories(fs::path(config.cache_path).parent_path());
                std::ofstream cache_out(config.cache_path);
                cache_out << json_str;
                cache_out.close();
                std::printf("[DATA]   Cached to %s\n", config.cache_path.c_str());
            }
        }
    }

    std::printf("[DATA]   Loaded %zu orders for %s\n",
                orders.size(), config.symbol.c_str());

    if (orders.empty()) {
        std::fprintf(stderr, "[ERROR]  No orders to process!\n");
        return 1;
    }

    // Print first 10 orders for verification
    std::printf("\n[DATA]   First 10 orders:\n");
    for (size_t i = 0; i < std::min<size_t>(10, orders.size()); ++i) {
        auto& o = orders[i];
        std::printf("  #%-6lu | %-4s %-6s | price: %-12s | qty: %-6u | ts: %lu\n",
                    o.order_id,
                    side_to_string(o.side),
                    order_type_to_string(o.type),
                    price_to_string(o.price).c_str(),
                    o.quantity,
                    o.timestamp);
    }
    std::printf("\n");

    // ─── Set Up Engine Components ───────────────────────────────────────
    LatencyProfiler profiler(orders.size());
    MatchingEngine engine(profiler);
    OrderQueue queue;

    // Determine replay speed
    double replay_speed = config.speed;
    if (config.mode == "max" || replay_speed <= 0) {
        replay_speed = 0.0;
    }

    MarketReplayer replayer(orders, queue, replay_speed);

    // ─── Launch Threads ─────────────────────────────────────────────────
    std::printf("[ENGINE] Starting matching engine...\n");
    std::printf("[REPLAY] Mode: %s | Speed: %s | Queue: %zu\n",
                (replay_speed <= 0) ? "MAX THROUGHPUT" : "FAST",
                (replay_speed <= 0) ? "unlimited" :
                    (std::to_string(static_cast<int>(replay_speed)) + "x").c_str(),
                OrderQueue::capacity());

    auto wall_start = std::chrono::high_resolution_clock::now();

    // Track peak throughput in 1-second windows
    std::atomic<uint64_t> peak_throughput_1s{0};
    std::atomic<uint64_t> engine_processed{0};

    // Feed thread
    std::thread feed_thread([&]() {
        replayer.run();
    });

    // Engine thread
    std::thread engine_thread([&]() {
        Order order;
        uint64_t local_count = 0;
        auto window_start = std::chrono::steady_clock::now();
        uint64_t window_count = 0;

        while (true) {
            if (queue.pop(order)) {
                engine.process_order(order);
                local_count++;
                window_count++;

                // Progress logging
                if (local_count % 1'000'000 == 0) {
                    auto now = std::chrono::high_resolution_clock::now();
                    double elapsed = std::chrono::duration<double>(
                        now - wall_start).count();
                    double throughput = local_count / elapsed;
                    std::printf("[ENGINE] %s orders processed | throughput: %.1fM/s | P99: %luns\n",
                                StatsReporter::format_number(local_count).c_str(),
                                throughput / 1e6,
                                profiler.percentile(99.0));
                }

                // Track 1-second throughput windows
                auto now_steady = std::chrono::steady_clock::now();
                auto window_elapsed = std::chrono::duration<double>(
                    now_steady - window_start).count();
                if (window_elapsed >= 1.0) {
                    uint64_t window_tps = static_cast<uint64_t>(window_count / window_elapsed);
                    uint64_t current_peak = peak_throughput_1s.load(std::memory_order_relaxed);
                    if (window_tps > current_peak) {
                        peak_throughput_1s.store(window_tps, std::memory_order_relaxed);
                    }
                    window_start = now_steady;
                    window_count = 0;
                }

            } else if (replayer.is_done()) {
                // Drain remaining items
                while (queue.pop(order)) {
                    engine.process_order(order);
                    local_count++;
                }
                break;
            } else {
                _mm_pause();
            }
        }

        engine_processed.store(local_count, std::memory_order_relaxed);
    });

    // Wait for both threads
    feed_thread.join();
    engine_thread.join();

    auto wall_end = std::chrono::high_resolution_clock::now();
    double elapsed_sec = std::chrono::duration<double>(wall_end - wall_start).count();

    // ─── Generate Report ────────────────────────────────────────────────
    ReportConfig report_config;
    report_config.symbol           = config.symbol;
    report_config.date             = config.start.substr(0, 10);
    report_config.elapsed_seconds  = elapsed_sec;
    report_config.total_submitted  = orders.size();
    report_config.output_path      = config.report_path;
    report_config.peak_throughput_1s = peak_throughput_1s.load();
    report_config.queue_high_watermark = replayer.queue_high_watermark();
    if (replayer.queue_samples() > 0) {
        report_config.queue_avg_utilization =
            static_cast<double>(replayer.queue_size_sum()) /
            (replayer.queue_samples() * OrderQueue::capacity());
    }

    StatsReporter reporter;
    reporter.print_terminal_report(engine, profiler, report_config);

    // Save reports
    fs::create_directories(config.report_path);
    reporter.write_csv_report(engine, profiler, report_config);
    reporter.write_text_report(engine, profiler, report_config);

    // ─── Validation Check ───────────────────────────────────────────────
    if (config.run_validation) {
        std::printf("\n--- VALIDATION RESULTS ---\n");
        auto& trades = engine.trade_log();
        std::printf("  Total trades: %zu\n", trades.size());

        for (size_t i = 0; i < trades.size(); ++i) {
            auto& t = trades[i];
            std::printf("  Trade #%zu: buy_id=%lu sell_id=%lu price=%s qty=%u\n",
                        i + 1, t.buy_order_id, t.sell_order_id,
                        price_to_string(t.price).c_str(), t.quantity);
        }

        bool pass = true;
        if (engine.get_price_violations() > 0) {
            std::printf("  FAIL: %lu price violations\n", engine.get_price_violations());
            pass = false;
        }
        if (engine.get_crossed_book_events() > 0) {
            std::printf("  FAIL: %lu crossed book events\n", engine.get_crossed_book_events());
            pass = false;
        }
        if (engine.get_qty_mismatches() > 0) {
            std::printf("  FAIL: %lu quantity mismatches\n", engine.get_qty_mismatches());
            pass = false;
        }

        std::printf("\n  Validation: %s\n\n", pass ? "PASSED" : "FAILED");
    }

    std::printf("[DONE]   Engine shutdown complete.\n\n");
    return 0;
}
