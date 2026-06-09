/// @file alpaca_fetcher.cpp
/// @brief AlpacaFetcher implementation — HTTP requests via libcurl.

#include "alpaca_fetcher.h"
#include "../../include/nlohmann/json.hpp"
#include <curl/curl.h>
#include <fstream>
#include <sstream>
#include <cstdio>
#include <stdexcept>

using json = nlohmann::json;

// ─── cURL Write Callback ────────────────────────────────────────────────────

static size_t write_callback(void* contents, size_t size, size_t nmemb,
                             std::string* output) {
    size_t total = size * nmemb;
    output->append(static_cast<char*>(contents), total);
    return total;
}

// ─── Constructor / Destructor ───────────────────────────────────────────────

AlpacaFetcher::AlpacaFetcher(const std::string& api_key,
                             const std::string& api_secret,
                             const std::string& base_url)
    : api_key_(api_key)
    , api_secret_(api_secret)
    , base_url_(base_url)
{
    curl_global_init(CURL_GLOBAL_ALL);
}

AlpacaFetcher::~AlpacaFetcher() {
    curl_global_cleanup();
}

// ─── HTTP GET ───────────────────────────────────────────────────────────────

std::string AlpacaFetcher::http_get(const std::string& url) {
    CURL* curl = curl_easy_init();
    if (!curl) {
        throw std::runtime_error("Failed to initialize libcurl");
    }

    std::string response;

    // Set URL
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());

    // Set auth headers
    struct curl_slist* headers = nullptr;
    std::string key_header = "APCA-API-KEY-ID: " + api_key_;
    std::string secret_header = "APCA-API-SECRET-KEY: " + api_secret_;
    headers = curl_slist_append(headers, key_header.c_str());
    headers = curl_slist_append(headers, secret_header.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);

    // Set write callback
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_callback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);

    // Follow redirects
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);

    // Timeout
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);

    // Perform request
    CURLcode res = curl_easy_perform(curl);
    if (res != CURLE_OK) {
        std::string err = curl_easy_strerror(res);
        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);
        throw std::runtime_error("HTTP GET failed: " + err);
    }

    // Check HTTP status
    long http_code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (http_code != 200) {
        throw std::runtime_error("HTTP " + std::to_string(http_code) +
                                 " response from " + url + "\nBody: " + response);
    }

    return response;
}

// ─── Fetch Quotes ───────────────────────────────────────────────────────────

std::string AlpacaFetcher::fetch_quotes(const std::string& symbol,
                                         const std::string& start,
                                         const std::string& end,
                                         const std::string& feed,
                                         int limit) {
    json all_quotes = json::array();
    std::string next_token;
    int page = 0;

    do {
        // Build URL
        std::string url = base_url_ + "/v2/stocks/" + symbol + "/quotes"
                        + "?start=" + start
                        + "&end=" + end
                        + "&limit=" + std::to_string(limit)
                        + "&feed=" + feed;

        if (!next_token.empty()) {
            url += "&page_token=" + next_token;
        }

        std::printf("[FETCH]  Page %d | URL: %s\n", ++page,
                    (url.substr(0, 80) + "...").c_str());

        std::string response = http_get(url);

        // Parse response
        json resp = json::parse(response);

        // Extract quotes
        if (resp.contains("quotes") && resp["quotes"].is_array()) {
            for (auto& q : resp["quotes"]) {
                all_quotes.push_back(q);
            }
        }

        // Extract next_page_token for pagination
        next_token.clear();
        if (resp.contains("next_page_token") && !resp["next_page_token"].is_null()) {
            next_token = resp["next_page_token"].get<std::string>();
        }

        std::printf("[FETCH]  Got %zu quotes so far (next_token: %s)\n",
                    all_quotes.size(),
                    next_token.empty() ? "none" : "yes");

    } while (!next_token.empty());

    // Return as JSON array string
    json result;
    result["quotes"] = all_quotes;
    return result.dump();
}

// ─── Fetch Trades ───────────────────────────────────────────────────────────

std::string AlpacaFetcher::fetch_trades(const std::string& symbol,
                                         const std::string& start,
                                         const std::string& end,
                                         const std::string& feed,
                                         int limit) {
    json all_trades = json::array();
    std::string next_token;

    do {
        std::string url = base_url_ + "/v2/stocks/" + symbol + "/trades"
                        + "?start=" + start
                        + "&end=" + end
                        + "&limit=" + std::to_string(limit)
                        + "&feed=" + feed;

        if (!next_token.empty()) {
            url += "&page_token=" + next_token;
        }

        std::string response = http_get(url);
        json resp = json::parse(response);

        if (resp.contains("trades") && resp["trades"].is_array()) {
            for (auto& t : resp["trades"]) {
                all_trades.push_back(t);
            }
        }

        next_token.clear();
        if (resp.contains("next_page_token") && !resp["next_page_token"].is_null()) {
            next_token = resp["next_page_token"].get<std::string>();
        }

    } while (!next_token.empty());

    json result;
    result["trades"] = all_trades;
    return result.dump();
}

// ─── Download to File ───────────────────────────────────────────────────────

size_t AlpacaFetcher::download_to_file(const std::string& symbol,
                                        const std::string& start,
                                        const std::string& end,
                                        const std::string& feed,
                                        const std::string& filepath) {
    std::string json_str = fetch_quotes(symbol, start, end, feed);

    std::ofstream out(filepath);
    if (!out.is_open()) {
        throw std::runtime_error("Cannot open file for writing: " + filepath);
    }
    out << json_str;
    out.close();

    // Count quotes
    json data = json::parse(json_str);
    size_t count = 0;
    if (data.contains("quotes")) {
        count = data["quotes"].size();
    }

    std::printf("[FETCH]  Saved %zu quotes to %s\n", count, filepath.c_str());
    return count;
}

// ─── Test Connection ────────────────────────────────────────────────────────

bool AlpacaFetcher::test_connection() {
    try {
        std::string url = base_url_ + "/v2/stocks/AAPL/quotes"
                        "?start=2024-01-15T14:30:00Z"
                        "&end=2024-01-15T14:31:00Z"
                        "&limit=1&feed=iex";
        std::string response = http_get(url);
        json resp = json::parse(response);
        return resp.contains("quotes");
    } catch (const std::exception& e) {
        std::fprintf(stderr, "[FETCH]  Connection test failed: %s\n", e.what());
        return false;
    }
}
