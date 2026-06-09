/// @file fyers_fetcher.cpp
/// @brief FyersFetcher implementation — HTTP requests to Fyers API v3 via libcurl.

#include "fyers_fetcher.h"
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

FyersFetcher::FyersFetcher(const std::string& client_id,
                           const std::string& access_token,
                           const std::string& base_url)
    : client_id_(client_id)
    , access_token_(access_token)
    , base_url_(base_url)
{
    curl_global_init(CURL_GLOBAL_ALL);
}

FyersFetcher::~FyersFetcher() {
    curl_global_cleanup();
}

// ─── HTTP GET ───────────────────────────────────────────────────────────────

std::string FyersFetcher::http_get(const std::string& url) {
    CURL* curl = curl_easy_init();
    if (!curl) {
        throw std::runtime_error("Failed to initialize libcurl");
    }

    std::string response;

    // Set URL
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());

    // Set Fyers auth header: "Authorization: client_id:access_token"
    struct curl_slist* headers = nullptr;
    std::string auth_header = "Authorization: " + client_id_ + ":" + access_token_;
    headers = curl_slist_append(headers, auth_header.c_str());
    headers = curl_slist_append(headers, "Content-Type: application/json");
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

// ─── Fetch History (Candles) ────────────────────────────────────────────────

std::string FyersFetcher::fetch_history(const std::string& symbol,
                                         const std::string& resolution,
                                         const std::string& range_from,
                                         const std::string& range_to) {
    // Build URL with query parameters
    std::string url = base_url_ + "/api/v3/history"
                    "?symbol=" + symbol +
                    "&resolution=" + resolution +
                    "&date_format=0" +       // 0 = "yyyy-mm-dd" format
                    "&range_from=" + range_from +
                    "&range_to=" + range_to +
                    "&cont_flag=0";          // 0 = non-continuous

    std::printf("[FYERS]  Fetching history: %s %s %s→%s\n",
                symbol.c_str(), resolution.c_str(),
                range_from.c_str(), range_to.c_str());

    std::string response = http_get(url);

    // Validate response
    json resp = json::parse(response);
    if (resp.contains("s") && resp["s"] == "ok") {
        size_t count = 0;
        if (resp.contains("candles") && resp["candles"].is_array()) {
            count = resp["candles"].size();
        }
        std::printf("[FYERS]  Got %zu candles\n", count);
    } else {
        std::string msg = resp.value("message", "Unknown error");
        std::fprintf(stderr, "[FYERS]  API error: %s\n", msg.c_str());
    }

    return response;
}

// ─── Fetch Quotes ───────────────────────────────────────────────────────────

std::string FyersFetcher::fetch_quotes(const std::string& symbol) {
    std::string url = base_url_ + "/api/v3/quotes"
                    "?symbols=" + symbol;

    std::printf("[FYERS]  Fetching quotes: %s\n", symbol.c_str());
    return http_get(url);
}

// ─── Fetch Market Depth ─────────────────────────────────────────────────────

std::string FyersFetcher::fetch_depth(const std::string& symbol) {
    std::string url = base_url_ + "/api/v3/depth"
                    "?symbol=" + symbol +
                    "&ohlcv_flag=1";

    std::printf("[FYERS]  Fetching depth: %s\n", symbol.c_str());
    return http_get(url);
}

// ─── Download to File ───────────────────────────────────────────────────────

size_t FyersFetcher::download_to_file(const std::string& symbol,
                                       const std::string& resolution,
                                       const std::string& range_from,
                                       const std::string& range_to,
                                       const std::string& filepath) {
    std::string json_str = fetch_history(symbol, resolution, range_from, range_to);

    std::ofstream out(filepath);
    if (!out.is_open()) {
        throw std::runtime_error("Cannot open file for writing: " + filepath);
    }
    out << json_str;
    out.close();

    // Count candles
    json data = json::parse(json_str);
    size_t count = 0;
    if (data.contains("candles") && data["candles"].is_array()) {
        count = data["candles"].size();
    }

    std::printf("[FYERS]  Saved %zu candles to %s\n", count, filepath.c_str());
    return count;
}

// ─── Test Connection ────────────────────────────────────────────────────────

bool FyersFetcher::test_connection() {
    try {
        // Try fetching a single day of NIFTY data as a test
        std::string url = base_url_ + "/api/v3/history"
                        "?symbol=NSE:NIFTY50-INDEX"
                        "&resolution=D"
                        "&date_format=0"
                        "&range_from=2024-01-15"
                        "&range_to=2024-01-15"
                        "&cont_flag=0";
        std::string response = http_get(url);
        json resp = json::parse(response);
        return resp.contains("s") && resp["s"] == "ok";
    } catch (const std::exception& e) {
        std::fprintf(stderr, "[FYERS]  Connection test failed: %s\n", e.what());
        return false;
    }
}
