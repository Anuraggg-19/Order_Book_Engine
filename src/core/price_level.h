#pragma once

/// @file price_level.h
/// @brief PriceLevel struct — a single price level in the order book.
///
/// Each price level contains a FIFO queue of orders at the same price.
/// Time priority is preserved by the deque ordering: front = earliest order.

#include "order.h"
#include <deque>

/// @brief A single price level in the order book.
/// @details Contains all orders resting at a given price, in time-priority order.
///          The deque preserves insertion order — front() is the earliest order.
struct PriceLevel {
    Price              price;       ///< The price of this level (fixed-point)
    std::deque<Order>  orders;      ///< FIFO queue — time priority preserved
    Quantity           total_qty;   ///< Sum of remaining_qty across all orders

    /// @brief Construct a PriceLevel at the given price.
    explicit PriceLevel(Price p = 0) noexcept
        : price(p), total_qty(0) {}

    /// @brief Add an order to the back of this level (newest = back).
    /// @complexity O(1) amortized
    void add(const Order& o) {
        orders.push_back(o);
        total_qty += o.remaining_qty;
    }

    /// @brief Remove the front (oldest) order from this level.
    /// @pre !orders.empty()
    /// @complexity O(1) amortized
    void remove_front() {
        if (!orders.empty()) {
            total_qty -= orders.front().remaining_qty;
            orders.pop_front();
        }
    }

    /// @brief Update total_qty after a partial fill on the front order.
    /// @param filled_qty The quantity that was just filled.
    void reduce_front_qty(Quantity filled_qty) {
        if (!orders.empty()) {
            orders.front().remaining_qty -= filled_qty;
            total_qty -= filled_qty;
        }
    }

    /// @brief Check if this price level has no orders.
    bool empty() const noexcept {
        return orders.empty();
    }

    /// @brief Number of orders at this price level.
    size_t order_count() const noexcept {
        return orders.size();
    }
};
