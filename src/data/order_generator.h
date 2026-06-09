#pragma once

/// @file order_generator.h
/// @brief SyntheticOrderGenerator — generates realistic order flow via random walk.
///
/// Used for:
///   - Offline development without API keys
///   - Stress testing the engine at extreme throughput
///   - Unit test data generation
///
/// The generator creates a random-walk price series around a base price,
/// then generates bid/ask orders around the current mid-price with configurable
/// spread, volatility, and cancel probability.

#include "../core/order.h"
#include <vector>
#include <cstdint>

class SyntheticOrderGenerator {
public:
    /// @brief Configuration for the synthetic generator.
    struct Config {
        size_t   num_orders     = 1'000'000;  ///< Number of orders to generate
        double   base_price     = 182.35;     ///< Starting mid-price
        double   spread         = 0.05;       ///< Initial bid-ask spread
        double   volatility     = 0.001;      ///< Price step volatility (fraction)
        double   cancel_rate    = 0.10;       ///< Fraction of orders that are cancels
        uint64_t start_time_ns  = 1705312200'000'000'000ULL;  ///< 2024-01-15 09:30:00 UTC
        uint64_t time_step_ns   = 1000;       ///< Nanoseconds between orders
        std::string symbol      = "AAPL";     ///< Ticker symbol
        unsigned seed           = 42;         ///< Random seed for reproducibility
    };

    /// @brief Construct a generator with the given configuration.
    /// @brief Construct with default configuration.
    SyntheticOrderGenerator();

    /// @brief Construct a generator with the given configuration.
    explicit SyntheticOrderGenerator(const Config& config);

    /// @brief Generate the full order sequence.
    /// @return Vector of orders sorted by timestamp.
    std::vector<Order> generate();

    /// @brief Generate a fixed validation dataset with known expected trades.
    /// @details Creates a 20-order sequence with pre-computed expected results.
    ///          Used for gold-standard correctness testing.
    /// @return Vector of exactly 20 orders.
    static std::vector<Order> generate_validation_set();

private:
    Config config_;
};
