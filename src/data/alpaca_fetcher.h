#pragma once

/// @file alpaca_fetcher.h
/// @brief AlpacaFetcher — fetches historical quotes and trades from Alpaca REST API.
///
/// Uses libcurl for HTTP GET requests with Alpaca authentication headers.
/// Handles pagination via next_page_token for full-day datasets.
/// Supports caching to disk to avoid hitting rate limits during development.

#include <string>
#include <vector>

class AlpacaFetcher {
public:
    /// @brief Construct an AlpacaFetcher with API credentials.
    /// @param api_key The Alpaca API Key ID (APCA-API-KEY-ID header).
    /// @param api_secret The Alpaca Secret Key (APCA-API-SECRET-KEY header).
    /// @param base_url Base URL for the data API (default: https://data.alpaca.markets).
    AlpacaFetcher(const std::string& api_key,
                  const std::string& api_secret,
                  const std::string& base_url = "https://data.alpaca.markets");

    ~AlpacaFetcher();

    /// @brief Fetch historical quotes for a symbol within a time range.
    /// @param symbol Ticker symbol (e.g. "AAPL").
    /// @param start ISO 8601 start time (e.g. "2024-01-15T09:30:00Z").
    /// @param end ISO 8601 end time (e.g. "2024-01-15T16:00:00Z").
    /// @param feed Data feed ("sip" for consolidated, "iex" for IEX).
    /// @param limit Max results per page (default 10000).
    /// @return Complete JSON response as a string (all pages concatenated into a JSON array).
    std::string fetch_quotes(const std::string& symbol,
                             const std::string& start,
                             const std::string& end,
                             const std::string& feed = "sip",
                             int limit = 10000);

    /// @brief Fetch historical trades for a symbol within a time range.
    std::string fetch_trades(const std::string& symbol,
                             const std::string& start,
                             const std::string& end,
                             const std::string& feed = "sip",
                             int limit = 10000);

    /// @brief Download quotes and save the complete JSON to a file.
    /// @param filepath Output file path.
    /// @return Number of quote records downloaded.
    size_t download_to_file(const std::string& symbol,
                            const std::string& start,
                            const std::string& end,
                            const std::string& feed,
                            const std::string& filepath);

    /// @brief Check if API credentials are valid by making a test request.
    /// @return true if the test request succeeds, false otherwise.
    bool test_connection();

private:
    /// @brief Perform an HTTP GET request and return the response body.
    /// @param url The full URL to fetch.
    /// @return Response body as a string.
    std::string http_get(const std::string& url);

    std::string api_key_;
    std::string api_secret_;
    std::string base_url_;
};
