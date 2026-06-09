/// @file data_parser.cpp
/// @brief DataParser implementation — JSON parsing, timestamp conversion, price conversion.

#include "data_parser.h"
#include "../../include/nlohmann/json.hpp"
#include <fstream>
#include <sstream>
#include <ctime>
#include <cstring>
#include <cstdio>
#include <algorithm>
#include <stdexcept>

using json = nlohmann::json;

// ─── Parse Quote JSON ───────────────────────────────────────────────────────

std::vector<Order> DataParser::parse_quote_json(const std::string& json_str) {
    std::vector<Order> orders;

    json data = json::parse(json_str);

    json quotes;
    if (data.contains("quotes") && data["quotes"].is_array()) {
        quotes = data["quotes"];
    } else if (data.is_array()) {
        quotes = data;
    } else {
        std::fprintf(stderr, "[PARSER] Warning: no 'quotes' array found in JSON\n");
        last_count_ = 0;
        return orders;
    }

    orders.reserve(quotes.size() * 2);  // 2 orders per quote (bid + ask)

    for (auto& q : quotes) {
        // Extract fields with defaults
        double bid_price = q.value("bp", 0.0);
        int    bid_size  = q.value("bs", 0);
        double ask_price = q.value("ap", 0.0);
        int    ask_size  = q.value("as", 0);
        std::string ts   = q.value("t", "");

        // Skip quotes with zero prices or sizes
        if (bid_price <= 0 && ask_price <= 0) continue;

        uint64_t timestamp = 0;
        if (!ts.empty()) {
            try {
                timestamp = parse_timestamp_ns(ts);
            } catch (...) {
                // Skip malformed timestamps
                continue;
            }
        }

        // Create BID order
        if (bid_price > 0 && bid_size > 0) {
            Order bid;
            bid.order_id      = next_order_id_++;
            bid.timestamp     = timestamp;
            bid.price         = to_fixed(bid_price);
            bid.quantity      = static_cast<Quantity>(bid_size);
            bid.remaining_qty = bid.quantity;
            bid.side          = Side::BID;
            bid.type          = OrderType::LIMIT;
            bid.status        = OrderStatus::NEW;
            bid.set_symbol(q.value("S", "UNKN"));  // Symbol field if present
            orders.push_back(bid);
        }

        // Create ASK order
        if (ask_price > 0 && ask_size > 0) {
            Order ask;
            ask.order_id      = next_order_id_++;
            ask.timestamp     = timestamp;
            ask.price         = to_fixed(ask_price);
            ask.quantity      = static_cast<Quantity>(ask_size);
            ask.remaining_qty = ask.quantity;
            ask.side          = Side::ASK;
            ask.type          = OrderType::LIMIT;
            ask.status        = OrderStatus::NEW;
            ask.set_symbol(q.value("S", "UNKN"));
            orders.push_back(ask);
        }
    }

    last_count_ = orders.size();
    return orders;
}

// ─── Parse Trade JSON ───────────────────────────────────────────────────────

std::vector<Order> DataParser::parse_trade_json(const std::string& json_str) {
    std::vector<Order> orders;

    json data = json::parse(json_str);

    json trades;
    if (data.contains("trades") && data["trades"].is_array()) {
        trades = data["trades"];
    } else if (data.is_array()) {
        trades = data;
    } else {
        last_count_ = 0;
        return orders;
    }

    orders.reserve(trades.size());

    for (auto& t : trades) {
        double price = t.value("p", 0.0);
        int    size  = t.value("s", 0);
        std::string ts = t.value("t", "");

        if (price <= 0 || size <= 0) continue;

        uint64_t timestamp = 0;
        if (!ts.empty()) {
            try {
                timestamp = parse_timestamp_ns(ts);
            } catch (...) {
                continue;
            }
        }

        // Trades are converted to market orders for replay
        Order o;
        o.order_id      = next_order_id_++;
        o.timestamp     = timestamp;
        o.price         = to_fixed(price);
        o.quantity      = static_cast<Quantity>(size);
        o.remaining_qty = o.quantity;
        o.side          = Side::BID;  // Default — direction inferred from context
        o.type          = OrderType::LIMIT;
        o.status        = OrderStatus::NEW;
        o.set_symbol(t.value("S", "UNKN"));
        orders.push_back(o);
    }

    last_count_ = orders.size();
    return orders;
}

// ─── Parse Timestamp ────────────────────────────────────────────────────────

uint64_t DataParser::parse_timestamp_ns(const std::string& ts) {
    // Expected format: "2024-01-15T14:30:00.123456789Z"
    //                   or "2024-01-15T14:30:00Z" (no fractional)

    // Step 1: Parse up to seconds
    struct tm tm_time = {};
    const char* str = ts.c_str();

    // Parse YYYY-MM-DDTHH:MM:SS
    const char* after_sec = strptime(str, "%Y-%m-%dT%H:%M:%S", &tm_time);
    if (!after_sec) {
        throw std::runtime_error("Failed to parse timestamp: " + ts);
    }

    // Convert to seconds since epoch (UTC)
    time_t epoch_sec = timegm(&tm_time);
    if (epoch_sec == -1) {
        throw std::runtime_error("timegm failed for: " + ts);
    }

    uint64_t ns_total = static_cast<uint64_t>(epoch_sec) * 1'000'000'000ULL;

    // Step 2: Extract fractional nanoseconds
    if (*after_sec == '.') {
        after_sec++;  // skip the '.'

        std::string frac;
        while (*after_sec && *after_sec != 'Z' && *after_sec != '+' && *after_sec != '-') {
            frac += *after_sec;
            after_sec++;
        }

        // Pad to 9 digits (nanosecond precision)
        while (frac.size() < 9) {
            frac += '0';
        }
        // Trim to 9 digits
        if (frac.size() > 9) {
            frac = frac.substr(0, 9);
        }

        uint64_t ns_frac = std::stoull(frac);
        ns_total += ns_frac;
    }

    return ns_total;
}

// ─── Load From File ─────────────────────────────────────────────────────────

std::string DataParser::load_from_file(const std::string& filepath) {
    std::ifstream in(filepath);
    if (!in.is_open()) {
        throw std::runtime_error("Cannot open file: " + filepath);
    }

    std::stringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

// ─── Extract Page Token ─────────────────────────────────────────────────────

std::string DataParser::extract_page_token(const std::string& json_str) {
    try {
        json data = json::parse(json_str);
        if (data.contains("next_page_token") && !data["next_page_token"].is_null()) {
            return data["next_page_token"].get<std::string>();
        }
    } catch (...) {
        // Parse error — no token
    }
    return "";
}

// ─── Parse Fyers Candle JSON ────────────────────────────────────────────────

std::vector<Order> DataParser::parse_fyers_candle_json(const std::string& json_str,
                                                       const std::string& symbol) {
    std::vector<Order> orders;

    json data = json::parse(json_str);

    // Check for API error
    if (data.contains("s") && data["s"] != "ok") {
        std::string msg = data.value("message", "Unknown error");
        std::fprintf(stderr, "[PARSER] Fyers API error: %s\n", msg.c_str());
        last_count_ = 0;
        return orders;
    }

    json candles;
    if (data.contains("candles") && data["candles"].is_array()) {
        candles = data["candles"];
    } else {
        std::fprintf(stderr, "[PARSER] Warning: no 'candles' array found in Fyers JSON\n");
        last_count_ = 0;
        return orders;
    }

    // Each candle: [timestamp_epoch, open, high, low, close, volume]
    // We generate 4 orders per candle for realistic two-sided flow:
    //   1. BID at low price with volume/4
    //   2. ASK at high price with volume/4
    //   3. BID at open price with volume/4
    //   4. ASK at close price with volume/4
    orders.reserve(candles.size() * 4);

    for (auto& c : candles) {
        if (!c.is_array() || c.size() < 6) continue;

        // Extract OHLCV fields
        int64_t epoch_sec = c[0].get<int64_t>();
        double  open_p    = c[1].get<double>();
        double  high_p    = c[2].get<double>();
        double  low_p     = c[3].get<double>();
        double  close_p   = c[4].get<double>();
        int64_t volume    = c[5].get<int64_t>();

        if (volume <= 0 || high_p <= 0) continue;

        // Convert epoch seconds to nanoseconds
        uint64_t ts_ns = static_cast<uint64_t>(epoch_sec) * 1'000'000'000ULL;

        // Distribute volume across 4 orders
        Quantity vol_each = std::max<Quantity>(1, static_cast<Quantity>(volume / 4));

        // Order 1: BID at low price (market maker buying at support)
        {
            Order o;
            o.order_id      = next_order_id_++;
            o.timestamp     = ts_ns;
            o.price         = to_fixed(low_p);
            o.quantity      = vol_each;
            o.remaining_qty = vol_each;
            o.side          = Side::BID;
            o.type          = OrderType::LIMIT;
            o.status        = OrderStatus::NEW;
            o.set_symbol(symbol);
            orders.push_back(o);
        }

        // Order 2: ASK at high price (market maker selling at resistance)
        {
            Order o;
            o.order_id      = next_order_id_++;
            o.timestamp     = ts_ns + 1;  // +1ns for ordering
            o.price         = to_fixed(high_p);
            o.quantity      = vol_each;
            o.remaining_qty = vol_each;
            o.side          = Side::ASK;
            o.type          = OrderType::LIMIT;
            o.status        = OrderStatus::NEW;
            o.set_symbol(symbol);
            orders.push_back(o);
        }

        // Order 3: BID at open price
        {
            Order o;
            o.order_id      = next_order_id_++;
            o.timestamp     = ts_ns + 2;
            o.price         = to_fixed(open_p);
            o.quantity      = vol_each;
            o.remaining_qty = vol_each;
            o.side          = Side::BID;
            o.type          = OrderType::LIMIT;
            o.status        = OrderStatus::NEW;
            o.set_symbol(symbol);
            orders.push_back(o);
        }

        // Order 4: ASK at close price
        {
            Order o;
            o.order_id      = next_order_id_++;
            o.timestamp     = ts_ns + 3;
            o.price         = to_fixed(close_p);
            o.quantity      = vol_each;
            o.remaining_qty = vol_each;
            o.side          = Side::ASK;
            o.type          = OrderType::LIMIT;
            o.status        = OrderStatus::NEW;
            o.set_symbol(symbol);
            orders.push_back(o);
        }
    }

    std::printf("[PARSER] Parsed %zu candles → %zu orders (%s)\n",
                candles.size(), orders.size(), symbol.c_str());

    last_count_ = orders.size();
    return orders;
}

// ─── Parse Fyers Depth JSON ─────────────────────────────────────────────────

std::vector<Order> DataParser::parse_fyers_depth_json(const std::string& json_str,
                                                      const std::string& symbol) {
    std::vector<Order> orders;

    json data = json::parse(json_str);

    // Fyers depth response: { "s": "ok", "d": { "NSE:RELIANCE-EQ": { ... } } }
    // Or sometimes: { "s": "ok", "d": [ { "v": { "depth": { ... } } } ] }

    json depth_obj;

    if (data.contains("d") && data["d"].is_object()) {
        // Try to find depth inside the symbol key
        for (auto& [key, val] : data["d"].items()) {
            if (val.contains("depth")) {
                depth_obj = val["depth"];
                break;
            }
        }
    } else if (data.contains("d") && data["d"].is_array()) {
        for (auto& item : data["d"]) {
            if (item.contains("v") && item["v"].contains("depth")) {
                depth_obj = item["v"]["depth"];
                break;
            }
        }
    }

    if (depth_obj.is_null() || depth_obj.empty()) {
        std::fprintf(stderr, "[PARSER] Warning: no depth data found in Fyers JSON\n");
        last_count_ = 0;
        return orders;
    }

    uint64_t ts_ns = static_cast<uint64_t>(std::time(nullptr)) * 1'000'000'000ULL;
    int offset = 0;

    // Parse buy side
    if (depth_obj.contains("buy") && depth_obj["buy"].is_array()) {
        for (auto& level : depth_obj["buy"]) {
            double price = level.value("price", 0.0);
            int    qty   = level.value("qty", 0);
            if (price <= 0 || qty <= 0) continue;

            Order o;
            o.order_id      = next_order_id_++;
            o.timestamp     = ts_ns + (offset++);
            o.price         = to_fixed(price);
            o.quantity      = static_cast<Quantity>(qty);
            o.remaining_qty = o.quantity;
            o.side          = Side::BID;
            o.type          = OrderType::LIMIT;
            o.status        = OrderStatus::NEW;
            o.set_symbol(symbol);
            orders.push_back(o);
        }
    }

    // Parse sell side
    if (depth_obj.contains("sell") && depth_obj["sell"].is_array()) {
        for (auto& level : depth_obj["sell"]) {
            double price = level.value("price", 0.0);
            int    qty   = level.value("qty", 0);
            if (price <= 0 || qty <= 0) continue;

            Order o;
            o.order_id      = next_order_id_++;
            o.timestamp     = ts_ns + (offset++);
            o.price         = to_fixed(price);
            o.quantity      = static_cast<Quantity>(qty);
            o.remaining_qty = o.quantity;
            o.side          = Side::ASK;
            o.type          = OrderType::LIMIT;
            o.status        = OrderStatus::NEW;
            o.set_symbol(symbol);
            orders.push_back(o);
        }
    }

    std::printf("[PARSER] Parsed %zu depth orders (%s)\n", orders.size(), symbol.c_str());

    last_count_ = orders.size();
    return orders;
}
