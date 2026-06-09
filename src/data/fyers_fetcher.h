#pragma once

/// @file fyers_fetcher.h
/// @brief FyersFetcher — fetches historical candle data and market depth from Fyers API v3.
///
/// Uses libcurl for HTTP GET requests with Fyers authentication.
/// Auth header format: "Authorization: <client_id>:<access_token>"
///
/// Fyers provides:
///   - Historical candles (OHLCV) via /api/v3/history
///   - Market depth (bid/ask) via /data/quotes
///
/// For the order book engine, candle data is converted into synthetic bid/ask
/// orders (open price → bid, close price → ask with volume).

#include <string>
#include <vector>

class FyersFetcher {
public:
    /// @brief Construct a FyersFetcher with API credentials.
    /// @param client_id The Fyers App ID (e.g. "XXXXXXXX-100").
    /// @param access_token The Fyers access token (from OAuth flow).
    /// @param base_url Base URL for the API (default: https://api-t1.fyers.in).
    FyersFetcher(const std::string& client_id,
                 const std::string& access_token,
                 const std::string& base_url = "https://api-t1.fyers.in");

    ~FyersFetcher();

    /// @brief Fetch historical candle data for a symbol.
    /// @param symbol Fyers-format symbol (e.g. "NSE:RELIANCE-EQ", "NSE:NIFTY50-INDEX").
    /// @param resolution Candle interval ("1" = 1 min, "5" = 5 min, "D" = daily).
    /// @param range_from Start date "YYYY-MM-DD".
    /// @param range_to End date "YYYY-MM-DD".
    /// @return Raw JSON response as a string.
    std::string fetch_history(const std::string& symbol,
                              const std::string& resolution,
                              const std::string& range_from,
                              const std::string& range_to);

    /// @brief Fetch market quotes (bid/ask/depth) for a symbol.
    /// @param symbol Fyers-format symbol.
    /// @return Raw JSON response as a string.
    std::string fetch_quotes(const std::string& symbol);

    /// @brief Fetch market depth (5/20 levels of bid/ask) for a symbol.
    /// @param symbol Fyers-format symbol.
    /// @return Raw JSON response as a string.
    std::string fetch_depth(const std::string& symbol);

    /// @brief Download historical candles and save to a file.
    /// @param filepath Output file path.
    /// @return Number of candle records downloaded.
    size_t download_to_file(const std::string& symbol,
                            const std::string& resolution,
                            const std::string& range_from,
                            const std::string& range_to,
                            const std::string& filepath);

    /// @brief Test if API credentials work.
    /// @return true if the test request succeeds.
    bool test_connection();

private:
    /// @brief Perform an HTTP GET request with auth headers.
    std::string http_get(const std::string& url);

    std::string client_id_;
    std::string access_token_;
    std::string base_url_;
};
