#pragma once

/// @file data_parser.h
/// @brief DataParser — parses API responses (Alpaca/Fyers) into Order objects.
///
/// Handles:
///   - Alpaca Quote JSON → 2 orders per quote (1 BID + 1 ASK)
///   - Alpaca Trade JSON → 1 order per trade
///   - Fyers Candle JSON → 2 orders per candle (BID at low, ASK at high)
///   - Fyers Depth JSON → multiple bid/ask orders from market depth
///   - ISO 8601 timestamp parsing with nanosecond precision
///   - Fixed-point price conversion
///   - Loading from cached JSON files on disk

#include "../core/order.h"
#include <string>
#include <vector>

class DataParser {
public:
    DataParser() = default;

    /// @brief Parse a JSON string containing quote data into Order objects.
    /// @param json_str Raw JSON string from Alpaca API (with "quotes" array).
    /// @return Vector of orders (2 per quote: 1 BID + 1 ASK).
    /// @details Each quote produces:
    ///   - BID order at bid_price/bid_size
    ///   - ASK order at ask_price/ask_size
    std::vector<Order> parse_quote_json(const std::string& json_str);

    /// @brief Parse a JSON string containing trade data into Order objects.
    /// @param json_str Raw JSON string from Alpaca API (with "trades" array).
    /// @return Vector of orders derived from trade data.
    std::vector<Order> parse_trade_json(const std::string& json_str);

    /// @brief Parse Fyers candle JSON into Order objects.
    /// @param json_str Raw JSON string from Fyers history API.
    /// @param symbol Symbol string for these orders (e.g. "NSE:RELIANCE-EQ").
    /// @return Vector of orders.
    /// @details Each candle [timestamp, open, high, low, close, volume] produces:
    ///   - BID order at low price with volume/2
    ///   - ASK order at high price with volume/2
    ///   - If open != close: additional BID at open, ASK at close (or vice versa)
    ///   This creates realistic two-sided order flow from OHLCV data.
    std::vector<Order> parse_fyers_candle_json(const std::string& json_str,
                                               const std::string& symbol = "UNKN");

    /// @brief Parse Fyers market depth JSON into Order objects.
    /// @param json_str Raw JSON from Fyers depth API.
    /// @param symbol Symbol string.
    /// @return Vector of bid/ask orders from the order book depth.
    std::vector<Order> parse_fyers_depth_json(const std::string& json_str,
                                              const std::string& symbol = "UNKN");

    /// @brief Parse an ISO 8601 timestamp string into nanoseconds since epoch.
    /// @param ts ISO 8601 string (e.g. "2024-01-15T14:30:00.123456789Z").
    /// @return Nanoseconds since Unix epoch.
    /// @details Parsing steps:
    ///   1. Parse up to seconds using strptime + timegm
    ///   2. Extract fractional part after '.' and before 'Z'
    ///   3. Pad/trim to exactly 9 digits
    ///   4. Result = seconds * 1_000_000_000 + nanoseconds
    static uint64_t parse_timestamp_ns(const std::string& ts);

    /// @brief Load a JSON string from a cached file on disk.
    /// @param filepath Path to the JSON file.
    /// @return File contents as a string.
    static std::string load_from_file(const std::string& filepath);

    /// @brief Extract the next_page_token from a JSON response.
    /// @param json_str Raw JSON response string.
    /// @return The next_page_token, or empty string if none.
    static std::string extract_page_token(const std::string& json_str);

    /// @brief Get the number of orders parsed in the last call.
    size_t last_parse_count() const { return last_count_; }

private:
    uint64_t next_order_id_ = 1;   ///< Auto-incrementing order ID generator
    size_t   last_count_ = 0;       ///< Count from last parse call
};
