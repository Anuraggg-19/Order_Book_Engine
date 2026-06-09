#pragma once

/// @file rdtsc.h
/// @brief High-resolution CPU timestamp counter utilities.
///
/// Uses the RDTSC instruction (with LFENCE serialization) to measure
/// cycle-accurate timestamps. Calibrated at startup against wall clock
/// to convert cycles → nanoseconds.
///
/// This is the foundation of all latency measurement in the engine.

#include <cstdint>
#include <chrono>
#include <thread>

// ─── RDTSC Instruction ──────────────────────────────────────────────────────

/// @brief Read the CPU timestamp counter (cycles since boot).
/// @details Uses LFENCE to serialize instruction execution before reading,
///          ensuring accurate cycle measurement.
/// @return Current cycle count.
inline uint64_t rdtsc_cycles() {
#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__)
    uint32_t lo, hi;
    __asm__ __volatile__ (
        "lfence\n\t"
        "rdtsc"
        : "=a" (lo), "=d" (hi)
    );
    return (static_cast<uint64_t>(hi) << 32) | lo;
#else
    // Fallback for non-x86 architectures: use steady_clock
    auto now = std::chrono::steady_clock::now();
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
        now.time_since_epoch()).count();
#endif
}

// ─── Calibration ────────────────────────────────────────────────────────────

/// @brief Global calibration constant: nanoseconds per cycle (scaled × 1000).
/// @details Set once at startup by calibrate_ns_per_cycle().
///          Stored as (ns * 1000 / cycles) to preserve precision without floats.
inline uint64_t g_ns_per_cycle_x1000 = 0;

/// @brief Calibrate the CPU frequency by measuring 100ms of wall clock time.
/// @details Sleeps for 100ms and measures the cycle count to establish
///          the relationship between RDTSC cycles and real nanoseconds.
/// @return Calibration factor: (ns * 1000) / cycles
inline uint64_t calibrate_ns_per_cycle() {
    auto start_wall = std::chrono::steady_clock::now();
    uint64_t start_cycles = rdtsc_cycles();

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    uint64_t end_cycles = rdtsc_cycles();
    auto end_wall = std::chrono::steady_clock::now();

    uint64_t elapsed_ns = std::chrono::duration_cast<
        std::chrono::nanoseconds>(end_wall - start_wall).count();
    uint64_t elapsed_cycles = end_cycles - start_cycles;

    if (elapsed_cycles == 0) return 1000;  // fallback: 1 cycle = 1 ns

    // ns_per_cycle * 1000 = (elapsed_ns * 1000) / elapsed_cycles
    g_ns_per_cycle_x1000 = (elapsed_ns * 1000) / elapsed_cycles;
    return g_ns_per_cycle_x1000;
}

/// @brief Convert a cycle count to nanoseconds using the calibrated factor.
/// @param cycles Number of RDTSC cycles.
/// @return Equivalent nanoseconds.
inline uint64_t cycles_to_ns(uint64_t cycles) {
    if (g_ns_per_cycle_x1000 == 0) {
        // Not calibrated yet — fallback (shouldn't happen in normal flow)
        return cycles;
    }
    return (cycles * g_ns_per_cycle_x1000) / 1000;
}
