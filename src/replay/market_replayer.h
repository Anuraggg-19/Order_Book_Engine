#pragma once

/// @file market_replayer.h
/// @brief MarketReplayer — controls how data enters the engine from the feed thread.
///
/// Supports three replay modes:
///   - Realtime (1x):  Inter-arrival timing matches original timestamps
///   - Fast (Nx):      Time compressed by speed_multiplier (e.g. 100x)
///   - Max throughput:  No delay — pushes as fast as possible
///
/// Runs on the feed thread and pushes orders into the SPSC queue.

#include "../core/order.h"
#include "../transport/spsc_queue.h"
#include <vector>
#include <atomic>

/// Queue type used throughout the system
using OrderQueue = SPSCQueue<Order, 65536>;

class MarketReplayer {
public:
    /// @brief Construct a replayer.
    /// @param orders Reference to the parsed order vector.
    /// @param queue Reference to the SPSC queue connecting feed → engine.
    /// @param speed Speed multiplier: 1.0 = realtime, 100.0 = 100x, 0.0 = max throughput.
    MarketReplayer(std::vector<Order>& orders,
                   OrderQueue& queue,
                   double speed = 100.0);

    /// @brief Run the replay. Blocks until all orders are dispatched.
    /// @details Called in the feed thread.
    void run();

    /// @brief Signal the replayer to stop.
    void stop() { running_ = false; }

    /// @brief Check if replay is complete.
    bool is_done() const { return done_; }

    /// @brief Get the number of orders dispatched so far.
    uint64_t dispatched_count() const { return dispatched_.load(std::memory_order_relaxed); }

    /// @brief Get high watermark of queue depth observed during replay.
    uint64_t queue_high_watermark() const { return queue_high_watermark_; }

    /// @brief Get the sum of queue sizes sampled (for average utilization).
    uint64_t queue_size_sum() const { return queue_size_sum_; }

    /// @brief Get the number of queue size samples taken.
    uint64_t queue_samples() const { return queue_samples_; }

private:
    /// @brief Replay with inter-arrival timing based on timestamps.
    void replay_with_timing();

    /// @brief Replay at maximum throughput — no delays.
    void replay_max_throughput();

    /// @brief Get current wall clock in nanoseconds.
    static uint64_t wall_clock_ns();

    std::vector<Order>& orders_;
    OrderQueue&         queue_;
    double              speed_multiplier_;
    std::atomic<bool>   running_{true};
    std::atomic<bool>   done_{false};
    std::atomic<uint64_t> dispatched_{0};
    uint64_t            queue_high_watermark_ = 0;
    uint64_t            queue_size_sum_ = 0;
    uint64_t            queue_samples_ = 0;
};
