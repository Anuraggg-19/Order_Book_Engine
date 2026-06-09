/// @file test_order_book.cpp
/// @brief Unit tests for OrderBook — add, cancel, best bid/ask, depth.

#include <gtest/gtest.h>
#include "core/order.h"
#include "core/order_book.h"

// Helper to create an order
static Order make_order(OrderID id, Side side, Price price, Quantity qty,
                        Timestamp ts = 0) {
    Order o;
    o.order_id      = id;
    o.timestamp     = ts;
    o.price         = price;
    o.quantity      = qty;
    o.remaining_qty = qty;
    o.side          = side;
    o.type          = OrderType::LIMIT;
    o.status        = OrderStatus::NEW;
    o.set_symbol("TEST");
    return o;
}

// ─── Tests ──────────────────────────────────────────────────────────────────

TEST(OrderBookTest, AddBidReturnsBestBid) {
    OrderBook book;
    book.add_order(make_order(1, Side::BID, to_fixed(100.0), 10));
    EXPECT_EQ(book.best_bid(), to_fixed(100.0));
}

TEST(OrderBookTest, AddAskReturnsBestAsk) {
    OrderBook book;
    book.add_order(make_order(1, Side::ASK, to_fixed(101.0), 10));
    EXPECT_EQ(book.best_ask(), to_fixed(101.0));
}

TEST(OrderBookTest, MultipleBidsBestBidIsHighest) {
    OrderBook book;
    book.add_order(make_order(1, Side::BID, to_fixed(99.0), 5));
    book.add_order(make_order(2, Side::BID, to_fixed(100.0), 5));
    book.add_order(make_order(3, Side::BID, to_fixed(98.0), 5));
    EXPECT_EQ(book.best_bid(), to_fixed(100.0));
}

TEST(OrderBookTest, MultipleAsksBestAskIsLowest) {
    OrderBook book;
    book.add_order(make_order(1, Side::ASK, to_fixed(102.0), 5));
    book.add_order(make_order(2, Side::ASK, to_fixed(100.5), 5));
    book.add_order(make_order(3, Side::ASK, to_fixed(103.0), 5));
    EXPECT_EQ(book.best_ask(), to_fixed(100.5));
}

TEST(OrderBookTest, RemoveBestBidUpdatesBestBid) {
    OrderBook book;
    book.add_order(make_order(1, Side::BID, to_fixed(100.0), 5));
    book.add_order(make_order(2, Side::BID, to_fixed(99.0), 5));

    book.cancel_order(1);
    EXPECT_EQ(book.best_bid(), to_fixed(99.0));
}

TEST(OrderBookTest, IsCrossedReturnsFalseForLegalBook) {
    OrderBook book;
    book.add_order(make_order(1, Side::BID, to_fixed(100.0), 5));
    book.add_order(make_order(2, Side::ASK, to_fixed(101.0), 5));
    EXPECT_FALSE(book.is_crossed());
}

TEST(OrderBookTest, CancelOrderRemovedFromBookAndLookup) {
    OrderBook book;
    book.add_order(make_order(1, Side::BID, to_fixed(100.0), 5));
    EXPECT_EQ(book.total_orders(), 1u);

    bool cancelled = book.cancel_order(1);
    EXPECT_TRUE(cancelled);
    EXPECT_EQ(book.total_orders(), 0u);
    EXPECT_EQ(book.best_bid(), INVALID_PRICE);
}

TEST(OrderBookTest, GetDepthReturnsTopNLevels) {
    OrderBook book;
    // Add 7 bid levels
    for (int i = 0; i < 7; ++i) {
        book.add_order(make_order(i + 1, Side::BID, to_fixed(100.0 - i), 5, i));
    }
    // Add 7 ask levels
    for (int i = 0; i < 7; ++i) {
        book.add_order(make_order(i + 101, Side::ASK, to_fixed(101.0 + i), 5, i));
    }

    std::vector<PriceLevel> bids_out, asks_out;
    book.get_depth(5, bids_out, asks_out);

    EXPECT_EQ(bids_out.size(), 5u);
    EXPECT_EQ(asks_out.size(), 5u);

    // Bids should be highest first
    EXPECT_EQ(bids_out[0].price, to_fixed(100.0));
    EXPECT_EQ(bids_out[4].price, to_fixed(96.0));

    // Asks should be lowest first
    EXPECT_EQ(asks_out[0].price, to_fixed(101.0));
    EXPECT_EQ(asks_out[4].price, to_fixed(105.0));
}

TEST(OrderBookTest, EmptyBookReturnsInvalidPrices) {
    OrderBook book;
    EXPECT_EQ(book.best_bid(), INVALID_PRICE);
    EXPECT_EQ(book.best_ask(), INVALID_PRICE);
    EXPECT_FALSE(book.is_crossed());
}

TEST(OrderBookTest, CancelNonExistentOrderReturnsFalse) {
    OrderBook book;
    EXPECT_FALSE(book.cancel_order(999));
}

TEST(OrderBookTest, QuantityAtPriceLevel) {
    OrderBook book;
    book.add_order(make_order(1, Side::BID, to_fixed(100.0), 5));
    book.add_order(make_order(2, Side::BID, to_fixed(100.0), 3));

    EXPECT_EQ(book.bid_qty_at(to_fixed(100.0)), 8u);
    EXPECT_EQ(book.bid_qty_at(to_fixed(99.0)), 0u);
}
