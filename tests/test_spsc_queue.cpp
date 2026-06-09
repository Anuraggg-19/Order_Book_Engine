/// @file test_spsc_queue.cpp
/// @brief Unit tests for SPSCQueue — push/pop, full, empty, concurrent correctness.

#include <gtest/gtest.h>
#include "transport/spsc_queue.h"
#include "core/order.h"
#include <thread>
#include <vector>
#include <atomic>

TEST(SPSCQueueTest, PushThenPopReturnsSameItem) {
    SPSCQueue<int, 16> q;

    EXPECT_TRUE(q.push(42));
    int val = 0;
    EXPECT_TRUE(q.pop(val));
    EXPECT_EQ(val, 42);
}

TEST(SPSCQueueTest, PushCapacityItemsQueueFull) {
    // Capacity is 16 but usable slots = CAPACITY - 1 = 15
    SPSCQueue<int, 16> q;

    for (int i = 0; i < 15; ++i) {
        EXPECT_TRUE(q.push(i)) << "Push failed at i=" << i;
    }
    // Queue should be full now
    EXPECT_FALSE(q.push(999));
}

TEST(SPSCQueueTest, PopFromEmptyReturnsFalse) {
    SPSCQueue<int, 16> q;
    int val = 0;
    EXPECT_FALSE(q.pop(val));
}

TEST(SPSCQueueTest, ConcurrentPushPopNoDataLoss) {
    constexpr size_t NUM_ITEMS = 100'000;
    SPSCQueue<uint64_t, 1024> q;

    std::atomic<bool> done{false};
    std::vector<uint64_t> received;
    received.reserve(NUM_ITEMS);

    // Consumer thread
    std::thread consumer([&]() {
        uint64_t val;
        uint64_t count = 0;
        while (count < NUM_ITEMS) {
            if (q.pop(val)) {
                received.push_back(val);
                count++;
            }
        }
    });

    // Producer thread (this thread)
    for (uint64_t i = 0; i < NUM_ITEMS; ++i) {
        while (!q.push(i)) {
            // spin
        }
    }

    consumer.join();

    // Verify all items received in order
    ASSERT_EQ(received.size(), NUM_ITEMS);
    for (uint64_t i = 0; i < NUM_ITEMS; ++i) {
        EXPECT_EQ(received[i], i) << "Mismatch at index " << i;
    }
}

TEST(SPSCQueueTest, TenMillionItemsThroughQueue) {
    constexpr size_t NUM_ITEMS = 10'000'000;
    SPSCQueue<uint64_t, 65536> q;

    std::atomic<uint64_t> sum_produced{0};
    std::atomic<uint64_t> sum_consumed{0};
    std::atomic<uint64_t> items_consumed{0};

    // Consumer thread
    std::thread consumer([&]() {
        uint64_t val;
        uint64_t local_sum = 0;
        uint64_t local_count = 0;
        while (local_count < NUM_ITEMS) {
            if (q.pop(val)) {
                local_sum += val;
                local_count++;
            }
        }
        sum_consumed.store(local_sum, std::memory_order_relaxed);
        items_consumed.store(local_count, std::memory_order_relaxed);
    });

    // Producer
    uint64_t local_sum = 0;
    for (uint64_t i = 0; i < NUM_ITEMS; ++i) {
        while (!q.push(i)) {
            // spin
        }
        local_sum += i;
    }
    sum_produced.store(local_sum, std::memory_order_relaxed);

    consumer.join();

    // All items should be received
    EXPECT_EQ(items_consumed.load(), NUM_ITEMS);
    // Sum should match (proves no data corruption)
    EXPECT_EQ(sum_consumed.load(), sum_produced.load());
}

TEST(SPSCQueueTest, OrderStructThroughQueue) {
    SPSCQueue<Order, 256> q;

    Order in;
    in.order_id      = 12345;
    in.price         = to_fixed(182.35);
    in.quantity      = 100;
    in.remaining_qty = 100;
    in.side          = Side::BID;
    in.type          = OrderType::LIMIT;
    in.set_symbol("AAPL");

    EXPECT_TRUE(q.push(in));

    Order out;
    EXPECT_TRUE(q.pop(out));

    EXPECT_EQ(out.order_id, 12345u);
    EXPECT_EQ(out.price, to_fixed(182.35));
    EXPECT_EQ(out.quantity, 100u);
    EXPECT_EQ(out.side, Side::BID);
    EXPECT_EQ(std::string(out.symbol), "AAPL");
}
