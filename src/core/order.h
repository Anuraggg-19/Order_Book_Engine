#pragma once

/// @file order.h
/// @brief Core data structures for the Order Book Engine.
///
/// All prices are stored as fixed-point integers (price * 10000) to eliminate
/// floating-point comparison bugs in the matching engine. All timestamps are
/// nanoseconds since Unix epoch.

#include <cstdint>
#include <cstring>
#include <string>
#include <cmath>

// ─── Type Aliases ────────────────────────────────────────────────────────────

/// Fixed-point price: store as integer (price * 10000)
/// e.g. $182.35 → 1823500
using Price     = int64_t;
using Quantity  = uint32_t;
using OrderID   = uint64_t;
using Timestamp = uint64_t;  // nanoseconds since epoch

// ─── Constants ───────────────────────────────────────────────────────────────

constexpr Price    PRICE_MULTIPLIER = 10000;
constexpr Price    MAX_PRICE        = INT64_MAX;
constexpr Price    MIN_PRICE        = 0;
constexpr Price    INVALID_PRICE    = -1;
constexpr OrderID  INVALID_ORDER_ID = 0;

// ─── Enums ───────────────────────────────────────────────────────────────────

enum class Side : uint8_t {
    BID = 0,
    ASK = 1
};

enum class OrderType : uint8_t {
    LIMIT  = 0,
    MARKET = 1,
    CANCEL = 2
};

enum class OrderStatus : uint8_t {
    NEW       = 0,
    PARTIAL   = 1,
    FILLED    = 2,
    CANCELLED = 3
};

// ─── Order Struct ────────────────────────────────────────────────────────────

/// @brief Represents a single order in the matching engine.
/// @details Aligned to 64 bytes (one cache line) for optimal cache performance.
///          All fields are sized to minimize padding and maximize cache efficiency.
struct alignas(64) Order {
    OrderID     order_id;         ///< Unique order identifier (8 bytes)
    Timestamp   timestamp;        ///< Nanoseconds since epoch — from Alpaca feed (8 bytes)
    Timestamp   engine_entry_ts;  ///< Set by engine on receipt via rdtsc (8 bytes)
    Price       price;            ///< Fixed-point price (× 10000) (8 bytes)
    Quantity    quantity;          ///< Original quantity (4 bytes)
    Quantity    remaining_qty;    ///< Decremented on partial fills (4 bytes)
    Side        side;             ///< BID or ASK (1 byte)
    OrderType   type;             ///< LIMIT, MARKET, or CANCEL (1 byte)
    OrderStatus status;           ///< NEW, PARTIAL, FILLED, CANCELLED (1 byte)
    char        symbol[8];        ///< Null-terminated ticker symbol (8 bytes)
    uint8_t     _pad[5];          ///< Padding to 64 bytes total

    /// @brief Default constructor — zero-initializes all fields.
    Order() noexcept
        : order_id(INVALID_ORDER_ID)
        , timestamp(0)
        , engine_entry_ts(0)
        , price(0)
        , quantity(0)
        , remaining_qty(0)
        , side(Side::BID)
        , type(OrderType::LIMIT)
        , status(OrderStatus::NEW)
        , _pad{}
    {
        std::memset(symbol, 0, sizeof(symbol));
    }

    /// @brief Set the symbol from a string.
    void set_symbol(const std::string& sym) noexcept {
        std::memset(symbol, 0, sizeof(symbol));
        std::memcpy(symbol, sym.c_str(),
                    std::min(sym.size(), sizeof(symbol) - 1));
    }

    /// @brief Get the symbol as a std::string.
    std::string get_symbol() const {
        return std::string(symbol);
    }

    /// @brief Check if this order is fully filled.
    bool is_filled() const noexcept {
        return remaining_qty == 0;
    }
};

// Verify struct size at compile time
static_assert(sizeof(Order) == 64, "Order must be exactly 64 bytes (one cache line)");

// ─── Trade Struct ────────────────────────────────────────────────────────────

/// @brief Represents an executed trade between two orders.
struct Trade {
    OrderID   buy_order_id;   ///< Buyer's order ID
    OrderID   sell_order_id;  ///< Seller's order ID
    Price     price;          ///< Execution price (fixed-point)
    Quantity  quantity;       ///< Matched quantity
    Timestamp timestamp;      ///< Nanoseconds — when trade was executed
    char      symbol[8];      ///< Ticker symbol

    Trade() noexcept
        : buy_order_id(0)
        , sell_order_id(0)
        , price(0)
        , quantity(0)
        , timestamp(0)
    {
        std::memset(symbol, 0, sizeof(symbol));
    }

    void set_symbol(const std::string& sym) noexcept {
        std::memset(symbol, 0, sizeof(symbol));
        std::memcpy(symbol, sym.c_str(),
                    std::min(sym.size(), sizeof(symbol) - 1));
    }
};

// ─── Utility Functions ───────────────────────────────────────────────────────

/// @brief Convert a floating-point price to fixed-point representation.
/// @param price The price as a double (e.g. 182.35)
/// @return Fixed-point integer (e.g. 1823500)
inline Price to_fixed(double price) {
    return static_cast<Price>(std::round(price * PRICE_MULTIPLIER));
}

/// @brief Convert a fixed-point price back to double for display.
/// @param price Fixed-point integer
/// @return Price as a double
inline double to_double(Price price) {
    return static_cast<double>(price) / PRICE_MULTIPLIER;
}

/// @brief Format a fixed-point price as a string with 4 decimal places.
inline std::string price_to_string(Price price) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.4f", to_double(price));
    return std::string(buf);
}

/// @brief Get human-readable side string.
inline const char* side_to_string(Side s) {
    return s == Side::BID ? "BID" : "ASK";
}

/// @brief Get human-readable order type string.
inline const char* order_type_to_string(OrderType t) {
    switch (t) {
        case OrderType::LIMIT:  return "LIMIT";
        case OrderType::MARKET: return "MARKET";
        case OrderType::CANCEL: return "CANCEL";
        default:                return "UNKNOWN";
    }
}

/// @brief Get human-readable order status string.
inline const char* order_status_to_string(OrderStatus s) {
    switch (s) {
        case OrderStatus::NEW:       return "NEW";
        case OrderStatus::PARTIAL:   return "PARTIAL";
        case OrderStatus::FILLED:    return "FILLED";
        case OrderStatus::CANCELLED: return "CANCELLED";
        default:                     return "UNKNOWN";
    }
}
