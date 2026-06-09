#pragma once

/// @file order_book.h
/// @brief OrderBook class — maintains bid and ask sides of the limit order book.
///
/// Bids are sorted in descending order (highest first).
/// Asks are sorted in ascending order (lowest first).
/// An unordered_map provides O(1) lookup for cancel operations.

#include "price_level.h"
#include <map>
#include <unordered_map>
#include <vector>
#include <functional>
#include <limits>

class OrderBook {
public:
    OrderBook() = default;

    /// @brief Add an order to the appropriate side of the book.
    /// @param o The order to add (must have side, price, remaining_qty set).
    /// @complexity O(log N) where N = number of price levels.
    void add_order(const Order& o);

    /// @brief Cancel an order by its ID.
    /// @param id The order ID to cancel.
    /// @return true if the order was found and removed, false otherwise.
    /// @complexity O(log N) for map lookup + O(K) for deque scan at that level.
    bool cancel_order(OrderID id);

    /// @brief Get the best (highest) bid price.
    /// @return The best bid price, or INVALID_PRICE if no bids exist.
    /// @complexity O(1) — begin() on sorted map.
    Price best_bid() const;

    /// @brief Get the best (lowest) ask price.
    /// @return The best ask price, or INVALID_PRICE if no asks exist.
    /// @complexity O(1) — begin() on sorted map.
    Price best_ask() const;

    /// @brief Get total quantity at a specific bid price.
    /// @complexity O(log N).
    Quantity bid_qty_at(Price p) const;

    /// @brief Get total quantity at a specific ask price.
    /// @complexity O(log N).
    Quantity ask_qty_at(Price p) const;

    /// @brief Check if the book is crossed (best_ask <= best_bid).
    /// @return true if crossed (invariant violation), false if healthy.
    /// @note INV-1: best_ask > best_bid must hold at all times.
    bool is_crossed() const;

    /// @brief Get the top N price levels from each side.
    /// @param levels Number of levels to retrieve per side.
    /// @param bids_out Output vector for bid levels (highest first).
    /// @param asks_out Output vector for ask levels (lowest first).
    void get_depth(int levels,
                   std::vector<PriceLevel>& bids_out,
                   std::vector<PriceLevel>& asks_out) const;

    /// @brief Check if the bid side is empty.
    bool bids_empty() const { return bids_.empty(); }

    /// @brief Check if the ask side is empty.
    bool asks_empty() const { return asks_.empty(); }

    /// @brief Number of distinct price levels on the bid side.
    size_t bid_levels() const { return bids_.size(); }

    /// @brief Number of distinct price levels on the ask side.
    size_t ask_levels() const { return asks_.size(); }

    /// @brief Total number of orders in the book (both sides).
    size_t total_orders() const { return order_lookup_.size(); }

    // ─── Direct Access (for MatchingEngine) ─────────────────────────────

    /// Bids: highest price first (descending)
    std::map<Price, PriceLevel, std::greater<Price>>& bids() { return bids_; }
    const std::map<Price, PriceLevel, std::greater<Price>>& bids() const { return bids_; }

    /// Asks: lowest price first (ascending)
    std::map<Price, PriceLevel>& asks() { return asks_; }
    const std::map<Price, PriceLevel>& asks() const { return asks_; }

private:
    /// Bids: highest price first
    std::map<Price, PriceLevel, std::greater<Price>> bids_;

    /// Asks: lowest price first (default std::less)
    std::map<Price, PriceLevel> asks_;

    /// O(1) lookup: OrderID → (Side, Price) for fast cancel
    std::unordered_map<OrderID, std::pair<Side, Price>> order_lookup_;
};
