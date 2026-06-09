/// @file market_replayer.cpp
/// @brief MarketReplayer implementation — timing control and queue dispatch.

#include "market_replayer.h"
#include <chrono>
#include <thread>
#include <cstdio>
#include <ctime>
#include <immintrin.h>  // for _mm_pause

MarketReplayer::MarketReplayer(std::vector<Order>& orders,
                               OrderQueue& queue,
                               double speed)
    : orders_(orders)
    , queue_(queue)
    , speed_multiplier_(speed)
{}

uint64_t MarketReplayer::wall_clock_ns() {
    auto now = std::chrono::steady_clock::now();
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
        now.time_since_epoch()).count();
}

void MarketReplayer::run() {
    if (orders_.empty()) {
        done_ = true;
        return;
    }

    std::printf("[REPLAY]  Mode: %s | Orders: %zu | Queue capacity: %zu\n",
                (speed_multiplier_ <= 0) ? "MAX THROUGHPUT" : "FAST",
                orders_.size(), OrderQueue::capacity());

    if (speed_multiplier_ <= 0) {
        replay_max_throughput();
    } else {
        replay_with_timing();
    }

    done_ = true;
    std::printf("[REPLAY]  Replay complete. Dispatched %lu orders.\n",
                dispatched_.load(std::memory_order_relaxed));
}

void MarketReplayer::replay_with_timing() {
    if (orders_.empty()) return;

    uint64_t base_order_time = orders_[0].timestamp;
    uint64_t base_wall_time  = wall_clock_ns();

    for (size_t i = 0; i < orders_.size() && running_; ++i) {
        auto& order = orders_[i];

        // Calculate when this order should be dispatched
        if (order.timestamp > base_order_time && speed_multiplier_ > 0) {
            uint64_t order_delta = order.timestamp - base_order_time;
            uint64_t wall_delta  = static_cast<uint64_t>(
                static_cast<double>(order_delta) / speed_multiplier_);

            uint64_t dispatch_time = base_wall_time + wall_delta;
            uint64_t now = wall_clock_ns();

            if (dispatch_time > now) {
                uint64_t sleep_ns = dispatch_time - now;
                // Only sleep if > 1µs (nanosleep overhead is ~50ns minimum)
                if (sleep_ns > 1000) {
                    struct timespec ts;
                    ts.tv_sec  = sleep_ns / 1'000'000'000ULL;
                    ts.tv_nsec = sleep_ns % 1'000'000'000ULL;
                    nanosleep(&ts, nullptr);
                }
            }
        }

        // Push to queue — spin if full
        while (!queue_.push(order) && running_) {
            _mm_pause();  // CPU pause — reduces power and improves spin-lock perf
        }

        // Track queue utilization
        size_t qsize = queue_.size();
        if (qsize > queue_high_watermark_) {
            queue_high_watermark_ = qsize;
        }
        queue_size_sum_ += qsize;
        queue_samples_++;

        dispatched_.fetch_add(1, std::memory_order_relaxed);

        // Progress logging every 1M orders
        uint64_t d = dispatched_.load(std::memory_order_relaxed);
        if (d % 1'000'000 == 0) {
            std::printf("[REPLAY]  Dispatched %s orders...\n",
                        std::to_string(d).c_str());
        }
    }
}

void MarketReplayer::replay_max_throughput() {
    for (size_t i = 0; i < orders_.size() && running_; ++i) {
        // Push to queue — spin if full
        while (!queue_.push(orders_[i]) && running_) {
            _mm_pause();
        }

        size_t qsize = queue_.size();
        if (qsize > queue_high_watermark_) {
            queue_high_watermark_ = qsize;
        }
        queue_size_sum_ += qsize;
        queue_samples_++;

        dispatched_.fetch_add(1, std::memory_order_relaxed);

        uint64_t d = dispatched_.load(std::memory_order_relaxed);
        if (d % 1'000'000 == 0) {
            std::printf("[REPLAY]  Dispatched %s orders (max speed)...\n",
                        std::to_string(d).c_str());
        }
    }
}
