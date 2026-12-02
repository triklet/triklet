#pragma once

#include <atomic>

// A word one task sets and others read, with no lock: a request, its answer,
// a handle. A record wider than a word crosses through RtosSnapshot.
template <typename T>
class RtosWord
{
public:
    constexpr explicit RtosWord(T initial)
        : word_(initial) {}

    void set(T v) { word_.store(v, std::memory_order_release); }
    T get() const { return word_.load(std::memory_order_acquire); }

private:
    std::atomic<T> word_;
};
