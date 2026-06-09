#pragma once

/// @file spsc_queue.h
/// @brief Lock-free Single Producer Single Consumer (SPSC) ring buffer queue.
///
/// Design:
///   - Ring buffer with power-of-2 capacity (for fast modular arithmetic via bitmask)
///   - head_ and tail_ are cache-line aligned to prevent false sharing
///   - push() uses release store on head_ (ensures item is written before consumer sees it)
///   - pop() uses acquire load on head_ (ensures consumer reads after item is written)
///   - Zero heap allocation after construction
///   - Suitable for the hot path between feed and engine threads
///
/// Memory ordering:
///   Producer (push): write item → release store head_
///   Consumer (pop):  acquire load head_ → read item → release store tail_

#include <atomic>
#include <cstddef>
#include <new>  // for std::hardware_destructive_interference_size

template<typename T, size_t CAPACITY>
class SPSCQueue {
    static_assert((CAPACITY & (CAPACITY - 1)) == 0,
                  "CAPACITY must be a power of 2");
    static_assert(CAPACITY > 0, "CAPACITY must be > 0");

    static constexpr size_t MASK = CAPACITY - 1;

public:
    SPSCQueue() = default;

    // Non-copyable, non-movable
    SPSCQueue(const SPSCQueue&)            = delete;
    SPSCQueue& operator=(const SPSCQueue&) = delete;
    SPSCQueue(SPSCQueue&&)                 = delete;
    SPSCQueue& operator=(SPSCQueue&&)      = delete;

    /// @brief Push an item onto the queue (producer side).
    /// @param item The item to push.
    /// @return true if successful, false if the queue is full.
    /// @complexity O(1).
    /// @note Called ONLY by the feed thread (producer).
    bool push(const T& item) {
        const size_t head = head_.load(std::memory_order_relaxed);
        const size_t tail = tail_.load(std::memory_order_acquire);

        // Check if queue is full
        if (((head + 1) & MASK) == (tail & MASK)) {
            return false;
        }

        // Write item to buffer BEFORE updating head
        buffer_[head & MASK] = item;

        // Release store: ensures the item write is visible before head update
        head_.store(head + 1, std::memory_order_release);
        return true;
    }

    /// @brief Pop an item from the queue (consumer side).
    /// @param item Output: the popped item.
    /// @return true if an item was popped, false if the queue is empty.
    /// @complexity O(1).
    /// @note Called ONLY by the engine thread (consumer).
    bool pop(T& item) {
        const size_t tail = tail_.load(std::memory_order_relaxed);
        const size_t head = head_.load(std::memory_order_acquire);

        // Check if queue is empty
        if ((tail & MASK) == (head & MASK) && tail == head) {
            return false;
        }

        // Read item from buffer
        item = buffer_[tail & MASK];

        // Release store: allows producer to reuse this slot
        tail_.store(tail + 1, std::memory_order_release);
        return true;
    }

    /// @brief Check if the queue is empty (approximate — racy but safe for diagnostics).
    bool empty() const {
        return head_.load(std::memory_order_acquire) ==
               tail_.load(std::memory_order_acquire);
    }

    /// @brief Get the current number of items in the queue (approximate).
    size_t size() const {
        size_t head = head_.load(std::memory_order_acquire);
        size_t tail = tail_.load(std::memory_order_acquire);
        return (head >= tail) ? (head - tail) : (CAPACITY - tail + head);
    }

    /// @brief Get the capacity of the queue.
    static constexpr size_t capacity() { return CAPACITY; }

private:
    // Cache-line alignment prevents false sharing between producer and consumer
    alignas(64) std::atomic<size_t> head_{0};   // producer writes here
    alignas(64) std::atomic<size_t> tail_{0};   // consumer reads here

    // Buffer — cache-line aligned for optimal access
    alignas(64) T buffer_[CAPACITY];
};
