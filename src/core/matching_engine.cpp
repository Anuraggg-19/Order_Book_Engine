/// @file matching_engine.cpp
/// @brief MatchingEngine implementation — price-time priority matching.

#include "matching_engine.h"
#include <algorithm>
#include <cstdio>
#include <cstring>

MatchingEngine::MatchingEngine(LatencyProfiler& profiler)
    : profiler_(profiler)
{
    trade_log_.reserve(1'000'000);  // Pre-allocate to avoid reallocs on hot path
}

void MatchingEngine::process_order(Order& o) {
    uint64_t entry_cycles = rdtsc_cycles();
    o.engine_entry_ts = entry_cycles;

    // ─── CANCEL dispatch ────────────────────────────────────────────────
    if (o.type == OrderType::CANCEL) {
        if (book_.cancel_order(o.order_id)) {
            o.status = OrderStatus::CANCELLED;
        }
        orders_cancelled_.fetch_add(1, std::memory_order_relaxed);
        orders_processed_.fetch_add(1, std::memory_order_relaxed);

        uint64_t exit_cycles = rdtsc_cycles();
        profiler_.record(cycles_to_ns(exit_cycles - entry_cycles));
        return;
    }

    // ─── MARKET dispatch ────────────────────────────────────────────────
    if (o.type == OrderType::MARKET) {
        // Market orders match at any price — set price to extreme
        o.price = (o.side == Side::BID) ? MAX_PRICE : MIN_PRICE;
        // Falls through to limit matching logic below
    }

    // ─── LIMIT matching ─────────────────────────────────────────────────
    auto trades = match_limit_order(o);

    // Record trades
    for (auto& t : trades) {
        trade_log_.push_back(t);
        total_volume_.fetch_add(t.quantity, std::memory_order_relaxed);
    }

    // If order has remaining quantity, rest on book
    if (o.remaining_qty > 0 && o.type != OrderType::MARKET) {
        rest_order(o);
        if (o.status == OrderStatus::PARTIAL) {
            orders_partial_.fetch_add(1, std::memory_order_relaxed);
        } else {
            orders_resting_.fetch_add(1, std::memory_order_relaxed);
        }
    } else if (o.remaining_qty == 0) {
        o.status = OrderStatus::FILLED;
        orders_matched_.fetch_add(1, std::memory_order_relaxed);
    } else {
        // Market order with remaining qty — no resting, still count
        orders_resting_.fetch_add(1, std::memory_order_relaxed);
    }

    // Check book invariants after processing
    check_book_invariants();

    orders_processed_.fetch_add(1, std::memory_order_relaxed);

    uint64_t exit_cycles = rdtsc_cycles();
    profiler_.record(cycles_to_ns(exit_cycles - entry_cycles));
}

std::vector<Trade> MatchingEngine::match_limit_order(Order& o) {
    std::vector<Trade> trades;

    while (o.remaining_qty > 0) {
        if (o.side == Side::BID) {
            // Buyer — match against asks (lowest first)
            if (book_.asks().empty()) break;

            auto ask_it = book_.asks().begin();
            // Check price cross: bid price >= ask price
            if (o.price < ask_it->first) break;

            auto& ask_level = ask_it->second;
            auto& resting = ask_level.orders.front();

            // Execute trade at resting order's price (maker price)
            // INV-2: trade.price == resting_order.price
            Quantity fill_qty = std::min(o.remaining_qty, resting.remaining_qty);

            Trade trade;
            trade.buy_order_id  = o.order_id;
            trade.sell_order_id = resting.order_id;
            trade.price         = resting.price;       // maker price
            trade.quantity      = fill_qty;
            trade.timestamp     = rdtsc_cycles();       // trade execution time
            std::memcpy(trade.symbol, o.symbol, sizeof(trade.symbol));

            // Verify trade invariants
            verify_trade(trade, o, resting);

            trades.push_back(trade);

            // Update quantities
            o.remaining_qty       -= fill_qty;
            resting.remaining_qty -= fill_qty;
            ask_level.total_qty   -= fill_qty;

            if (o.remaining_qty > 0 && o.status != OrderStatus::PARTIAL) {
                o.status = OrderStatus::PARTIAL;
            }

            // Remove fully filled resting order
            if (resting.remaining_qty == 0) {
                resting.status = OrderStatus::FILLED;
                ask_level.orders.pop_front();

                // Clean up empty price level
                if (ask_level.empty()) {
                    book_.asks().erase(ask_it);
                }

                // Remove from lookup (cancel won't find it)
                // This is safe because we access the book directly
            }

        } else {
            // Seller — match against bids (highest first)
            if (book_.bids().empty()) break;

            auto bid_it = book_.bids().begin();
            // Check price cross: ask price <= bid price
            if (o.price > bid_it->first) break;

            auto& bid_level = bid_it->second;
            auto& resting = bid_level.orders.front();

            Quantity fill_qty = std::min(o.remaining_qty, resting.remaining_qty);

            Trade trade;
            trade.buy_order_id  = resting.order_id;
            trade.sell_order_id = o.order_id;
            trade.price         = resting.price;       // maker price
            trade.quantity      = fill_qty;
            trade.timestamp     = rdtsc_cycles();
            std::memcpy(trade.symbol, o.symbol, sizeof(trade.symbol));

            verify_trade(trade, resting, o);

            trades.push_back(trade);

            o.remaining_qty       -= fill_qty;
            resting.remaining_qty -= fill_qty;
            bid_level.total_qty   -= fill_qty;

            if (o.remaining_qty > 0 && o.status != OrderStatus::PARTIAL) {
                o.status = OrderStatus::PARTIAL;
            }

            if (resting.remaining_qty == 0) {
                resting.status = OrderStatus::FILLED;
                bid_level.orders.pop_front();

                if (bid_level.empty()) {
                    book_.bids().erase(bid_it);
                }
            }
        }
    }

    return trades;
}

void MatchingEngine::rest_order(const Order& o) {
    book_.add_order(o);
}

void MatchingEngine::verify_trade(const Trade& t, const Order& buyer, const Order& seller) {
    // INV-2: trade.price == resting_order.price (already guaranteed by construction)

    // INV-3: buyer willing to pay >= trade price
    if (buyer.price < t.price && buyer.type != OrderType::MARKET) {
        price_violations_.fetch_add(1, std::memory_order_relaxed);
        std::fprintf(stderr, "[VIOLATION] INV-3: buyer price %s < trade price %s\n",
                     price_to_string(buyer.price).c_str(),
                     price_to_string(t.price).c_str());
    }

    // INV-4: seller willing to accept <= trade price
    if (seller.price > t.price && seller.type != OrderType::MARKET) {
        price_violations_.fetch_add(1, std::memory_order_relaxed);
        std::fprintf(stderr, "[VIOLATION] INV-4: seller price %s > trade price %s\n",
                     price_to_string(seller.price).c_str(),
                     price_to_string(t.price).c_str());
    }

    // INV-5: trade qty <= buyer remaining
    if (t.quantity > buyer.remaining_qty) {
        qty_mismatches_.fetch_add(1, std::memory_order_relaxed);
        std::fprintf(stderr, "[VIOLATION] INV-5: trade qty %u > buyer remaining %u\n",
                     t.quantity, buyer.remaining_qty);
    }

    // INV-6: trade qty <= seller remaining
    if (t.quantity > seller.remaining_qty) {
        qty_mismatches_.fetch_add(1, std::memory_order_relaxed);
        std::fprintf(stderr, "[VIOLATION] INV-6: trade qty %u > seller remaining %u\n",
                     t.quantity, seller.remaining_qty);
    }
}

void MatchingEngine::check_book_invariants() {
    // INV-1: best_ask > best_bid (no crossed book)
    if (book_.is_crossed()) {
        crossed_book_events_.fetch_add(1, std::memory_order_relaxed);
        std::fprintf(stderr, "[VIOLATION] INV-1: crossed book! best_bid=%s best_ask=%s\n",
                     price_to_string(book_.best_bid()).c_str(),
                     price_to_string(book_.best_ask()).c_str());
    }
}
