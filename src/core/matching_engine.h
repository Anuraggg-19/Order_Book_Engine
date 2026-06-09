#pragma once

/// @file matching_engine.h
/// @brief MatchingEngine — price-time priority matching with invariant checking.
///
/// The matching engine processes incoming orders against the order book:
///   - CANCEL orders are removed from the book
///   - MARKET orders are treated as limit orders at MAX/MIN price
///   - LIMIT orders cross the spread if possible, otherwise rest on the book
///
/// All trades are verified against invariants INV-1 through INV-8.

#include "order_book.h"
#include "../metrics/latency_profiler.h"
#include "../metrics/rdtsc.h"
#include <vector>
#include <atomic>
#include <cstdio>

class MatchingEngine {
public:
    /// @brief Construct a MatchingEngine with a reference to a latency profiler.
    explicit MatchingEngine(LatencyProfiler& profiler);

    /// @brief Process a single order through the engine.
    /// @details Dispatches based on order type:
    ///   - CANCEL → look up and remove from book
    ///   - MARKET → set price to MAX/MIN, then match as limit
    ///   - LIMIT  → attempt to cross spread, rest residual
    /// @param o The order to process (modified in-place: status, remaining_qty, engine_entry_ts).
    void process_order(Order& o);

    // ─── Accessors ──────────────────────────────────────────────────────

    /// @brief Get the trade log.
    const std::vector<Trade>& trade_log() const { return trade_log_; }

    /// @brief Get the order book (read-only).
    const OrderBook& book() const { return book_; }
    OrderBook& book() { return book_; }

    // ─── Counters ───────────────────────────────────────────────────────

    uint64_t get_orders_processed()    const { return orders_processed_.load(std::memory_order_relaxed); }
    uint64_t get_orders_matched()      const { return orders_matched_.load(std::memory_order_relaxed); }
    uint64_t get_orders_partial()      const { return orders_partial_.load(std::memory_order_relaxed); }
    uint64_t get_orders_resting()      const { return orders_resting_.load(std::memory_order_relaxed); }
    uint64_t get_orders_cancelled()    const { return orders_cancelled_.load(std::memory_order_relaxed); }
    uint64_t get_price_violations()    const { return price_violations_.load(std::memory_order_relaxed); }
    uint64_t get_time_violations()     const { return time_violations_.load(std::memory_order_relaxed); }
    uint64_t get_crossed_book_events() const { return crossed_book_events_.load(std::memory_order_relaxed); }
    uint64_t get_qty_mismatches()      const { return qty_mismatches_.load(std::memory_order_relaxed); }
    uint64_t get_total_volume()        const { return total_volume_.load(std::memory_order_relaxed); }

private:
    /// @brief Attempt to match a limit order against the opposite side.
    /// @return Vector of trades generated.
    std::vector<Trade> match_limit_order(Order& o);

    /// @brief Rest an unmatched (or partially matched) order on the book.
    void rest_order(const Order& o);

    /// @brief Verify a trade against invariants INV-2 through INV-6.
    /// @details Logs violations and increments counters but does not crash.
    void verify_trade(const Trade& t, const Order& aggressive, const Order& resting);

    /// @brief Check book-level invariants (INV-1: no crossed book).
    void check_book_invariants();

    // ─── Members ────────────────────────────────────────────────────────

    OrderBook          book_;
    LatencyProfiler&   profiler_;
    std::vector<Trade> trade_log_;

    // Counters — atomic for thread-safe reads from stats reporter
    std::atomic<uint64_t> orders_processed_{0};
    std::atomic<uint64_t> orders_matched_{0};
    std::atomic<uint64_t> orders_partial_{0};
    std::atomic<uint64_t> orders_resting_{0};
    std::atomic<uint64_t> orders_cancelled_{0};
    std::atomic<uint64_t> price_violations_{0};
    std::atomic<uint64_t> time_violations_{0};
    std::atomic<uint64_t> crossed_book_events_{0};
    std::atomic<uint64_t> qty_mismatches_{0};
    std::atomic<uint64_t> total_volume_{0};
};
