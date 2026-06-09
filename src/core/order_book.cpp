/// @file order_book.cpp
/// @brief OrderBook implementation — add, cancel, query operations.

#include "order_book.h"
#include <algorithm>

void OrderBook::add_order(const Order& o) {
    if (o.side == Side::BID) {
        auto it = bids_.find(o.price);
        if (it == bids_.end()) {
            auto [inserted, _] = bids_.emplace(o.price, PriceLevel(o.price));
            inserted->second.add(o);
        } else {
            it->second.add(o);
        }
    } else {
        auto it = asks_.find(o.price);
        if (it == asks_.end()) {
            auto [inserted, _] = asks_.emplace(o.price, PriceLevel(o.price));
            inserted->second.add(o);
        } else {
            it->second.add(o);
        }
    }

    // Register in lookup map for O(1) cancel
    order_lookup_[o.order_id] = {o.side, o.price};
}

bool OrderBook::cancel_order(OrderID id) {
    auto lookup_it = order_lookup_.find(id);
    if (lookup_it == order_lookup_.end()) {
        return false;  // Order not found — graceful handling
    }

    auto [side, price] = lookup_it->second;

    if (side == Side::BID) {
        auto map_it = bids_.find(price);
        if (map_it != bids_.end()) {
            auto& orders = map_it->second.orders;
            for (auto it = orders.begin(); it != orders.end(); ++it) {
                if (it->order_id == id) {
                    map_it->second.total_qty -= it->remaining_qty;
                    orders.erase(it);
                    break;
                }
            }
            // Remove empty price level
            if (map_it->second.empty()) {
                bids_.erase(map_it);
            }
        }
    } else {
        auto map_it = asks_.find(price);
        if (map_it != asks_.end()) {
            auto& orders = map_it->second.orders;
            for (auto it = orders.begin(); it != orders.end(); ++it) {
                if (it->order_id == id) {
                    map_it->second.total_qty -= it->remaining_qty;
                    orders.erase(it);
                    break;
                }
            }
            if (map_it->second.empty()) {
                asks_.erase(map_it);
            }
        }
    }

    order_lookup_.erase(lookup_it);
    return true;
}

Price OrderBook::best_bid() const {
    if (bids_.empty()) return INVALID_PRICE;
    return bids_.begin()->first;
}

Price OrderBook::best_ask() const {
    if (asks_.empty()) return INVALID_PRICE;
    return asks_.begin()->first;
}

Quantity OrderBook::bid_qty_at(Price p) const {
    auto it = bids_.find(p);
    if (it == bids_.end()) return 0;
    return it->second.total_qty;
}

Quantity OrderBook::ask_qty_at(Price p) const {
    auto it = asks_.find(p);
    if (it == asks_.end()) return 0;
    return it->second.total_qty;
}

bool OrderBook::is_crossed() const {
    // INV-1: best_ask > best_bid must hold
    // If either side is empty, book is not crossed
    if (bids_.empty() || asks_.empty()) return false;
    return best_ask() <= best_bid();
}

void OrderBook::get_depth(int levels,
                          std::vector<PriceLevel>& bids_out,
                          std::vector<PriceLevel>& asks_out) const {
    bids_out.clear();
    asks_out.clear();

    int count = 0;
    for (auto it = bids_.begin(); it != bids_.end() && count < levels; ++it, ++count) {
        bids_out.push_back(it->second);
    }

    count = 0;
    for (auto it = asks_.begin(); it != asks_.end() && count < levels; ++it, ++count) {
        asks_out.push_back(it->second);
    }
}
