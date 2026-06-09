cmake_minimum_required(VERSION 3.20)
project(OrderBookEngine VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Release build with full optimization
set(CMAKE_CXX_FLAGS_RELEASE "-O3 -march=native -mtune=native -DNDEBUG")

# Debug build with sanitizers
set(CMAKE_CXX_FLAGS_DEBUG "-O0 -g -fsanitize=address -fno-omit-frame-pointer")

# Warnings
add_compile_options(-Wall -Wextra -Wpedantic)

# Required: libcurl
find_package(CURL REQUIRED)

# Required: threads
find_package(Threads REQUIRED)

# ─── Main Executable ────────────────────────────────────────────────────────

add_executable(order_book_engine
    src/main.cpp
    src/data/alpaca_fetcher.cpp
    src/data/fyers_fetcher.cpp
    src/data/data_parser.cpp
    src/data/order_generator.cpp
    src/core/order_book.cpp
    src/core/matching_engine.cpp
    src/replay/market_replayer.cpp
    src/metrics/latency_profiler.cpp
    src/metrics/stats_reporter.cpp
)

target_include_directories(order_book_engine PRIVATE
    src/
    include/
)

target_link_libraries(order_book_engine PRIVATE
    CURL::libcurl
    Threads::Threads
)

# ─── Tests ───────────────────────────────────────────────────────────────────

find_package(GTest QUIET)

if(GTest_FOUND)
    enable_testing()

    add_executable(run_tests
        tests/test_matching_engine.cpp
        tests/test_order_book.cpp
        tests/test_spsc_queue.cpp
        tests/test_data_parser.cpp
        # Reuse source files
        src/data/data_parser.cpp
        src/data/order_generator.cpp
        src/core/order_book.cpp
        src/core/matching_engine.cpp
        src/metrics/latency_profiler.cpp
        src/metrics/stats_reporter.cpp
    )

    target_include_directories(run_tests PRIVATE
        src/
        include/
    )

    target_link_libraries(run_tests PRIVATE
        GTest::gtest_main
        Threads::Threads
    )

    include(GoogleTest)
    gtest_discover_tests(run_tests)

    message(STATUS "GoogleTest found — test target enabled")
else()
    message(STATUS "GoogleTest not found — test target disabled (install with: sudo apt install libgtest-dev)")
endif()
