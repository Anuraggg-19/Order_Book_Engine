# Order Book Engine

**High-Performance Limit Order Book Engine with Market Replay**

A C++20 low-latency matching engine that processes real historical market data from Alpaca Markets through a lock-free SPSC queue, implementing price-time priority order matching with comprehensive benchmarking.

## Architecture

```
┌─────────────────────────────────────────────────────────────────┐
│                     FEED LAYER (Thread 1)                       │
│  AlpacaFetcher ──▶ DataParser ──▶ MarketReplayer               │
└───────────────────────────┬─────────────────────────────────────┘
                            │ push()
                   ┌────────▼────────┐
                   │  SPSC Queue     │
                   │  (lock-free)    │
                   └────────┬────────┘
                            │ pop()
┌───────────────────────────▼─────────────────────────────────────┐
│                    ENGINE LAYER (Thread 2)                       │
│  MatchingEngine ──▶ OrderBook ──▶ TradeLog ──▶ Metrics         │
└─────────────────────────────────────────────────────────────────┘
                            │
                   ┌────────▼────────┐
                   │  StatsReporter  │
                   │  (terminal/CSV) │
                   └─────────────────┘
```

## Quick Start

### Prerequisites

```bash
sudo apt install cmake libcurl4-openssl-dev libgtest-dev
```

### Build

```bash
cd order_book_engine
mkdir build && cd build

# Release build (for benchmarking)
cmake .. -DCMAKE_BUILD_TYPE=Release
make -j$(nproc)

# Debug build (for development)
cmake .. -DCMAKE_BUILD_TYPE=Debug
make -j$(nproc)
```

### Run

```bash
# Synthetic data (no API keys needed)
./order_book_engine --synthetic

# Validation test (hand-crafted 20-order sequence)
./order_book_engine --validate

# Max throughput benchmark
./order_book_engine --synthetic --benchmark

# With real Alpaca data (requires API keys in config)
./order_book_engine --config ../config/config.json

# Run tests
./run_tests
```

## Configuration

Edit `config/config.json` with your Alpaca API keys:

```json
{
    "alpaca": {
        "api_key": "YOUR_ALPACA_API_KEY_ID",
        "api_secret": "YOUR_ALPACA_SECRET_KEY"
    }
}
```

**Getting API keys:**
1. Go to [app.alpaca.markets](https://app.alpaca.markets/)
2. Navigate to Home → API Keys → Generate New Keys
3. Paper trading keys work for historical data access

## Key Features

- **Lock-free SPSC Queue** — Cache-line aligned, release/acquire semantics
- **Price-Time Priority Matching** — Exact matching with 8 invariant checks
- **Fixed-Point Arithmetic** — All prices as int64_t × 10000, zero floating-point bugs
- **Sub-microsecond Latency** — RDTSC-calibrated nanosecond measurements
- **Comprehensive Metrics** — P50/P95/P99/P999/P9999 latency, throughput, histograms

## Project Structure

```
order_book_engine/
├── CMakeLists.txt
├── config/config.json          # API keys (gitignored)
├── include/nlohmann/json.hpp   # Vendored JSON library
├── src/
│   ├── main.cpp                # Entry point
│   ├── core/                   # Order, OrderBook, MatchingEngine
│   ├── data/                   # AlpacaFetcher, DataParser, OrderGenerator
│   ├── transport/              # SPSCQueue (lock-free ring buffer)
│   ├── replay/                 # MarketReplayer (speed control)
│   └── metrics/                # RDTSC, LatencyProfiler, StatsReporter
├── tests/                      # GoogleTest unit tests
└── data/
    ├── raw/                    # Cached API data (gitignored)
    └── reports/                # Benchmark output
```

## License

This project is for educational and portfolio purposes.
