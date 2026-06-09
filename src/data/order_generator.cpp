/// @file order_generator.cpp
/// @brief SyntheticOrderGenerator implementation — random walk order flow.

#include "order_generator.h"
#include <random>
#include <algorithm>
#include <cstring>

SyntheticOrderGenerator::SyntheticOrderGenerator()
    : config_(Config{})
{}

SyntheticOrderGenerator::SyntheticOrderGenerator(const Config& config)
    : config_(config)
{}

std::vector<Order> SyntheticOrderGenerator::generate() {
    std::vector<Order> orders;
    orders.reserve(config_.num_orders);

    std::mt19937_64 rng(config_.seed);
    std::normal_distribution<double> price_step(0.0, config_.volatility * config_.base_price);
    std::uniform_real_distribution<double> side_dist(0.0, 1.0);
    std::uniform_real_distribution<double> cancel_dist(0.0, 1.0);
    std::uniform_int_distribution<int> qty_dist(1, 10);  // 1-10 lots

    double mid_price = config_.base_price;
    uint64_t current_time = config_.start_time_ns;
    OrderID next_id = 1;

    // Track resting order IDs for cancel generation
    std::vector<OrderID> resting_ids;

    for (size_t i = 0; i < config_.num_orders; ++i) {
        // Random walk the mid-price
        mid_price += price_step(rng);
        if (mid_price < 1.0) mid_price = 1.0;  // Floor at $1

        current_time += config_.time_step_ns;

        // Decide: cancel or new order?
        if (!resting_ids.empty() && cancel_dist(rng) < config_.cancel_rate) {
            // Generate cancel order
            std::uniform_int_distribution<size_t> idx_dist(0, resting_ids.size() - 1);
            size_t idx = idx_dist(rng);

            Order cancel;
            cancel.order_id  = resting_ids[idx];  // Cancel an existing order
            cancel.timestamp = current_time;
            cancel.type      = OrderType::CANCEL;
            cancel.set_symbol(config_.symbol);
            orders.push_back(cancel);

            // Remove from tracking
            resting_ids.erase(resting_ids.begin() + idx);
        } else {
            // Generate new limit order
            Order o;
            o.order_id  = next_id++;
            o.timestamp = current_time;
            o.type      = OrderType::LIMIT;
            o.status    = OrderStatus::NEW;
            o.set_symbol(config_.symbol);

            if (side_dist(rng) < 0.5) {
                // BID — slightly below mid
                o.side  = Side::BID;
                double offset = std::abs(price_step(rng)) + config_.spread / 2.0;
                o.price = to_fixed(mid_price - offset);
            } else {
                // ASK — slightly above mid
                o.side  = Side::ASK;
                double offset = std::abs(price_step(rng)) + config_.spread / 2.0;
                o.price = to_fixed(mid_price + offset);
            }

            o.quantity      = static_cast<Quantity>(qty_dist(rng));
            o.remaining_qty = o.quantity;

            orders.push_back(o);
            resting_ids.push_back(o.order_id);
        }
    }

    return orders;
}

// ─── Validation Set ─────────────────────────────────────────────────────────

std::vector<Order> SyntheticOrderGenerator::generate_validation_set() {
    std::vector<Order> orders;
    orders.reserve(20);

    auto make_order = [](OrderID id, Timestamp ts, Side side, OrderType type,
                         Price price, Quantity qty) -> Order {
        Order o;
        o.order_id      = id;
        o.timestamp     = ts;
        o.side          = side;
        o.type          = type;
        o.price         = price;
        o.quantity      = qty;
        o.remaining_qty = qty;
        o.status        = OrderStatus::NEW;
        o.set_symbol("TEST");
        return o;
    };

    uint64_t t = 1000000000ULL;  // Base timestamp

    // Phase 1: Build the book with 5 bids + 5 asks (no crosses)
    // Bids: 100.00, 99.50, 99.00, 98.50, 98.00
    // Asks: 100.50, 101.00, 101.50, 102.00, 102.50
    orders.push_back(make_order(1,  t + 100, Side::BID, OrderType::LIMIT, to_fixed(100.00), 10));
    orders.push_back(make_order(2,  t + 200, Side::BID, OrderType::LIMIT, to_fixed(99.50),  5));
    orders.push_back(make_order(3,  t + 300, Side::BID, OrderType::LIMIT, to_fixed(99.00),  8));
    orders.push_back(make_order(4,  t + 400, Side::BID, OrderType::LIMIT, to_fixed(98.50),  3));
    orders.push_back(make_order(5,  t + 500, Side::BID, OrderType::LIMIT, to_fixed(98.00),  12));

    orders.push_back(make_order(6,  t + 600, Side::ASK, OrderType::LIMIT, to_fixed(100.50), 10));
    orders.push_back(make_order(7,  t + 700, Side::ASK, OrderType::LIMIT, to_fixed(101.00), 5));
    orders.push_back(make_order(8,  t + 800, Side::ASK, OrderType::LIMIT, to_fixed(101.50), 8));
    orders.push_back(make_order(9,  t + 900, Side::ASK, OrderType::LIMIT, to_fixed(102.00), 3));
    orders.push_back(make_order(10, t + 1000, Side::ASK, OrderType::LIMIT, to_fixed(102.50), 12));

    // Phase 2: Aggressive order that crosses spread
    // BID at 100.50 for qty 7 → should match ASK #6 (100.50 x 10)
    // Expected trade: buy_id=11, sell_id=6, price=100.50, qty=7
    orders.push_back(make_order(11, t + 1100, Side::BID, OrderType::LIMIT, to_fixed(100.50), 7));

    // Phase 3: Aggressive order that sweeps multiple levels
    // BID at 101.50 for qty 12 → should match:
    //   ASK #6 remainder (100.50 x 3), then ASK #7 (101.00 x 5), then ASK #8 (101.50 x 4/8)
    // Expected trades:
    //   buy_id=12, sell_id=6, price=100.50, qty=3
    //   buy_id=12, sell_id=7, price=101.00, qty=5
    //   buy_id=12, sell_id=8, price=101.50, qty=4
    orders.push_back(make_order(12, t + 1200, Side::BID, OrderType::LIMIT, to_fixed(101.50), 12));

    // Phase 4: Cancel an existing order
    // Cancel BID #4 (98.50 x 3)
    orders.push_back(make_order(4, t + 1300, Side::BID, OrderType::CANCEL, 0, 0));

    // Phase 5: ASK that crosses into bids
    // ASK at 99.50 for qty 8 → should match BID #1 (100.00 x 10)
    // Expected trade: buy_id=1, sell_id=13, price=100.00, qty=8
    orders.push_back(make_order(13, t + 1400, Side::ASK, OrderType::LIMIT, to_fixed(99.50), 8));

    // Phase 6: Time priority test — two bids at same price
    orders.push_back(make_order(14, t + 1500, Side::BID, OrderType::LIMIT, to_fixed(99.00), 3));
    orders.push_back(make_order(15, t + 1600, Side::BID, OrderType::LIMIT, to_fixed(99.00), 5));

    // ASK at 99.00 for qty 5 → should match BID #3 first (earlier timestamp), then BID #14
    // Expected trades:
    //   buy_id=3, sell_id=16, price=99.00, qty=5 (partial fill of #3 which has 8)
    orders.push_back(make_order(16, t + 1700, Side::ASK, OrderType::LIMIT, to_fixed(99.00), 5));

    // Phase 7: Market order
    // Market BUY qty 4 → should match best ask (remaining ASK #8 at 101.50 x 4)
    orders.push_back(make_order(17, t + 1800, Side::BID, OrderType::MARKET, 0, 4));

    // Phase 8: Partial fill with residual resting
    // BID at 103.00 for qty 20 → should sweep remaining asks, residual rests on book
    orders.push_back(make_order(18, t + 1900, Side::BID, OrderType::LIMIT, to_fixed(103.00), 20));

    // Phase 9: Cancel non-existent order — should not crash
    orders.push_back(make_order(999, t + 2000, Side::BID, OrderType::CANCEL, 0, 0));

    return orders;
}
