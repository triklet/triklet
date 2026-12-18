#pragma once

#include <atomic>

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
