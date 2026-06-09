/// @file test_matching_engine.cpp
/// @brief Unit tests for MatchingEngine — price-time priority, fills, cancels.

#include <gtest/gtest.h>
#include "core/order.h"
#include "core/matching_engine.h"
#include "metrics/latency_profiler.h"
#include "metrics/rdtsc.h"

class MatchingEngineTest : public ::testing::Test {
protected:
    void SetUp() override {
        // Ensure RDTSC is calibrated
        if (g_ns_per_cycle_x1000 == 0) {
            g_ns_per_cycle_x1000 = 1000;  // 1 cycle = 1 ns for testing
        }
    }

    LatencyProfiler profiler_{1000};

    static Order make_order(OrderID id, Side side, OrderType type,
                            Price price, Quantity qty, Timestamp ts = 0) {
        Order o;
        o.order_id      = id;
        o.timestamp     = ts;
        o.price         = price;
        o.quantity      = qty;
        o.remaining_qty = qty;
        o.side          = side;
        o.type          = type;
        o.status        = OrderStatus::NEW;
        o.set_symbol("TEST");
        return o;
    }
};

TEST_F(MatchingEngineTest, SingleBuyAndSellAtSamePriceProducesOneTrade) {
    MatchingEngine engine(profiler_);

    auto ask = make_order(1, Side::ASK, OrderType::LIMIT, to_fixed(100.0), 10);
    engine.process_order(ask);

    auto bid = make_order(2, Side::BID, OrderType::LIMIT, to_fixed(100.0), 10);
    engine.process_order(bid);

    EXPECT_EQ(engine.trade_log().size(), 1u);
    EXPECT_EQ(engine.trade_log()[0].quantity, 10u);
    EXPECT_EQ(engine.trade_log()[0].price, to_fixed(100.0));
}

TEST_F(MatchingEngineTest, PartialFillBuyQtyGreaterThanSellQty) {
    MatchingEngine engine(profiler_);

    auto ask = make_order(1, Side::ASK, OrderType::LIMIT, to_fixed(100.0), 5);
    engine.process_order(ask);

    auto bid = make_order(2, Side::BID, OrderType::LIMIT, to_fixed(100.0), 10);
    engine.process_order(bid);

    EXPECT_EQ(engine.trade_log().size(), 1u);
    EXPECT_EQ(engine.trade_log()[0].quantity, 5u);

    // Residual bid should be on book
    EXPECT_EQ(engine.book().best_bid(), to_fixed(100.0));
    EXPECT_EQ(engine.book().bid_qty_at(to_fixed(100.0)), 5u);
}

TEST_F(MatchingEngineTest, PartialFillBuyQtyLessThanSellQty) {
    MatchingEngine engine(profiler_);

    auto ask = make_order(1, Side::ASK, OrderType::LIMIT, to_fixed(100.0), 10);
    engine.process_order(ask);

    auto bid = make_order(2, Side::BID, OrderType::LIMIT, to_fixed(100.0), 5);
    engine.process_order(bid);

    EXPECT_EQ(engine.trade_log().size(), 1u);
    EXPECT_EQ(engine.trade_log()[0].quantity, 5u);

    // Residual ask should be on book
    EXPECT_EQ(engine.book().best_ask(), to_fixed(100.0));
    EXPECT_EQ(engine.book().ask_qty_at(to_fixed(100.0)), 5u);
}

TEST_F(MatchingEngineTest, MultiplePriceLevelsBestAskMatchedFirst) {
    MatchingEngine engine(profiler_);

    auto ask1 = make_order(1, Side::ASK, OrderType::LIMIT, to_fixed(102.0), 5);
    auto ask2 = make_order(2, Side::ASK, OrderType::LIMIT, to_fixed(100.0), 5);
    auto ask3 = make_order(3, Side::ASK, OrderType::LIMIT, to_fixed(101.0), 5);
    engine.process_order(ask1);
    engine.process_order(ask2);
    engine.process_order(ask3);

    // Bid at 101.0 should match ask2 (100.0) first, then ask3 (101.0)
    auto bid = make_order(4, Side::BID, OrderType::LIMIT, to_fixed(101.0), 8);
    engine.process_order(bid);

    ASSERT_EQ(engine.trade_log().size(), 2u);
    EXPECT_EQ(engine.trade_log()[0].price, to_fixed(100.0));  // Best ask matched first
    EXPECT_EQ(engine.trade_log()[0].quantity, 5u);
    EXPECT_EQ(engine.trade_log()[1].price, to_fixed(101.0));
    EXPECT_EQ(engine.trade_log()[1].quantity, 3u);
}

TEST_F(MatchingEngineTest, TimePriorityTwoBidsAtSamePriceEarlierMatchedFirst) {
    MatchingEngine engine(profiler_);

    // Two bids at same price, different timestamps
    auto bid1 = make_order(1, Side::BID, OrderType::LIMIT, to_fixed(100.0), 5, 1000);
    auto bid2 = make_order(2, Side::BID, OrderType::LIMIT, to_fixed(100.0), 5, 2000);
    engine.process_order(bid1);
    engine.process_order(bid2);

    // Ask should match bid1 (earlier timestamp) first
    auto ask = make_order(3, Side::ASK, OrderType::LIMIT, to_fixed(100.0), 3);
    engine.process_order(ask);

    ASSERT_EQ(engine.trade_log().size(), 1u);
    EXPECT_EQ(engine.trade_log()[0].buy_order_id, 1u);  // bid1 matched first
    EXPECT_EQ(engine.trade_log()[0].quantity, 3u);
}

TEST_F(MatchingEngineTest, MarketOrderMatchesAtAnyPrice) {
    MatchingEngine engine(profiler_);

    auto ask = make_order(1, Side::ASK, OrderType::LIMIT, to_fixed(200.0), 5);
    engine.process_order(ask);

    auto market_bid = make_order(2, Side::BID, OrderType::MARKET, 0, 3);
    engine.process_order(market_bid);

    ASSERT_EQ(engine.trade_log().size(), 1u);
    EXPECT_EQ(engine.trade_log()[0].price, to_fixed(200.0));
    EXPECT_EQ(engine.trade_log()[0].quantity, 3u);
}

TEST_F(MatchingEngineTest, CancelExistingOrderNotMatchedAfterCancellation) {
    MatchingEngine engine(profiler_);

    auto ask = make_order(1, Side::ASK, OrderType::LIMIT, to_fixed(100.0), 5);
    engine.process_order(ask);

    // Cancel the ask
    auto cancel = make_order(1, Side::ASK, OrderType::CANCEL, 0, 0);
    engine.process_order(cancel);

    // Bid should NOT match (ask was cancelled)
    auto bid = make_order(2, Side::BID, OrderType::LIMIT, to_fixed(100.0), 5);
    engine.process_order(bid);

    EXPECT_EQ(engine.trade_log().size(), 0u);
    EXPECT_EQ(engine.book().best_bid(), to_fixed(100.0));
}

TEST_F(MatchingEngineTest, CancelNonExistentOrderNoCrash) {
    MatchingEngine engine(profiler_);

    auto cancel = make_order(999, Side::BID, OrderType::CANCEL, 0, 0);
    // Should not crash
    EXPECT_NO_THROW(engine.process_order(cancel));
}

TEST_F(MatchingEngineTest, CrossedBookNeverOccursAfterOperations) {
    MatchingEngine engine(profiler_);

    // Add bids and asks
    for (int i = 0; i < 10; ++i) {
        auto bid = make_order(i + 1, Side::BID, OrderType::LIMIT,
                              to_fixed(100.0 - i * 0.5), 5, i);
        engine.process_order(bid);
    }
    for (int i = 0; i < 10; ++i) {
        auto ask = make_order(i + 100, Side::ASK, OrderType::LIMIT,
                              to_fixed(101.0 + i * 0.5), 5, i);
        engine.process_order(ask);
    }

    // Aggressive orders
    auto aggressive_bid = make_order(200, Side::BID, OrderType::LIMIT,
                                     to_fixed(102.0), 3);
    engine.process_order(aggressive_bid);

    auto aggressive_ask = make_order(201, Side::ASK, OrderType::LIMIT,
                                     to_fixed(99.0), 3);
    engine.process_order(aggressive_ask);

    EXPECT_FALSE(engine.book().is_crossed());
    EXPECT_EQ(engine.get_crossed_book_events(), 0u);
}

TEST_F(MatchingEngineTest, NoMatchWhenNoPriceCross) {
    MatchingEngine engine(profiler_);

    auto ask = make_order(1, Side::ASK, OrderType::LIMIT, to_fixed(102.0), 5);
    engine.process_order(ask);

    auto bid = make_order(2, Side::BID, OrderType::LIMIT, to_fixed(100.0), 5);
    engine.process_order(bid);

    EXPECT_EQ(engine.trade_log().size(), 0u);
    EXPECT_EQ(engine.book().best_bid(), to_fixed(100.0));
    EXPECT_EQ(engine.book().best_ask(), to_fixed(102.0));
}
