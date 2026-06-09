/// @file test_data_parser.cpp
/// @brief Unit tests for DataParser — timestamp parsing, price conversion, JSON parsing.

#include <gtest/gtest.h>
#include "data/data_parser.h"
#include "core/order.h"

// ─── Timestamp Parsing Tests ────────────────────────────────────────────────

TEST(DataParserTest, ParseTimestampWithNanoseconds) {
    // 2024-01-15T14:30:00.123456789Z
    uint64_t ns = DataParser::parse_timestamp_ns("2024-01-15T14:30:00.123456789Z");

    // 2024-01-15 14:30:00 UTC = 1705326600 seconds since epoch
    uint64_t expected_seconds = 1705326600ULL;
    uint64_t expected_ns = expected_seconds * 1'000'000'000ULL + 123456789ULL;

    EXPECT_EQ(ns, expected_ns);
}

TEST(DataParserTest, ParseTimestampWithoutFractional) {
    // 2024-01-15T09:30:00Z
    uint64_t ns = DataParser::parse_timestamp_ns("2024-01-15T09:30:00Z");

    uint64_t expected_seconds = 1705308600ULL;
    uint64_t expected_ns = expected_seconds * 1'000'000'000ULL;

    EXPECT_EQ(ns, expected_ns);
}

TEST(DataParserTest, ParseTimestampWithMilliseconds) {
    // 2024-01-15T14:30:00.123Z — only 3 fractional digits
    uint64_t ns = DataParser::parse_timestamp_ns("2024-01-15T14:30:00.123Z");

    uint64_t expected_seconds = 1705326600ULL;
    uint64_t expected_ns = expected_seconds * 1'000'000'000ULL + 123000000ULL;

    EXPECT_EQ(ns, expected_ns);
}

// ─── Fixed-Point Price Conversion Tests ─────────────────────────────────────

TEST(DataParserTest, ToFixedStandardPrice) {
    EXPECT_EQ(to_fixed(182.35), 1823500);
}

TEST(DataParserTest, ToFixedSmallPrice) {
    EXPECT_EQ(to_fixed(0.05), 500);
}

TEST(DataParserTest, ToFixedWholeNumber) {
    EXPECT_EQ(to_fixed(100.0), 1000000);
}

TEST(DataParserTest, ToDoubleRoundTrip) {
    Price p = to_fixed(182.35);
    double d = to_double(p);
    EXPECT_NEAR(d, 182.35, 0.0001);
}

// ─── JSON Parsing Tests ────────────────────────────────────────────────────

TEST(DataParserTest, ParseQuoteJsonProducesCorrectOrders) {
    std::string json_str = R"({
        "quotes": [
            {
                "t": "2024-01-15T14:30:00.123456789Z",
                "bp": 182.30,
                "bs": 5,
                "ap": 182.35,
                "as": 3,
                "S": "AAPL"
            }
        ]
    })";

    DataParser parser;
    auto orders = parser.parse_quote_json(json_str);

    ASSERT_EQ(orders.size(), 2u);  // 1 bid + 1 ask

    // Check BID order
    EXPECT_EQ(orders[0].side, Side::BID);
    EXPECT_EQ(orders[0].price, to_fixed(182.30));
    EXPECT_EQ(orders[0].quantity, 5u);
    EXPECT_EQ(std::string(orders[0].symbol), "AAPL");

    // Check ASK order
    EXPECT_EQ(orders[1].side, Side::ASK);
    EXPECT_EQ(orders[1].price, to_fixed(182.35));
    EXPECT_EQ(orders[1].quantity, 3u);
}

TEST(DataParserTest, ParseQuoteJsonMultipleQuotes) {
    std::string json_str = R"({
        "quotes": [
            {"t": "2024-01-15T14:30:00Z", "bp": 100.0, "bs": 10, "ap": 100.5, "as": 8},
            {"t": "2024-01-15T14:30:01Z", "bp": 100.1, "bs": 5, "ap": 100.6, "as": 3}
        ]
    })";

    DataParser parser;
    auto orders = parser.parse_quote_json(json_str);

    EXPECT_EQ(orders.size(), 4u);  // 2 quotes × 2 orders each
}

TEST(DataParserTest, ParseQuoteJsonSkipsZeroPrices) {
    std::string json_str = R"({
        "quotes": [
            {"t": "2024-01-15T14:30:00Z", "bp": 0.0, "bs": 0, "ap": 0.0, "as": 0}
        ]
    })";

    DataParser parser;
    auto orders = parser.parse_quote_json(json_str);

    EXPECT_EQ(orders.size(), 0u);
}

TEST(DataParserTest, ExtractPageToken) {
    std::string json_str = R"({
        "quotes": [],
        "next_page_token": "abc123xyz"
    })";

    std::string token = DataParser::extract_page_token(json_str);
    EXPECT_EQ(token, "abc123xyz");
}

TEST(DataParserTest, ExtractPageTokenNull) {
    std::string json_str = R"({
        "quotes": [],
        "next_page_token": null
    })";

    std::string token = DataParser::extract_page_token(json_str);
    EXPECT_EQ(token, "");
}

TEST(DataParserTest, ExtractPageTokenMissing) {
    std::string json_str = R"({"quotes": []})";

    std::string token = DataParser::extract_page_token(json_str);
    EXPECT_EQ(token, "");
}
