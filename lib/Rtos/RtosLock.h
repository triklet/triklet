#pragma once

#include <mutex>

// A lock two tasks each hold for a few lines, over state too wide for a word:
// held while a Held lives.
class RtosLock
{
public:
    class Held
    {
    public:
        explicit Held(RtosLock &lock)
            : lock_(lock) { lock_.mutex_.lock(); }
        ~Held() { lock_.mutex_.unlock(); }
        Held(const Held &) = delete;
        Held &operator=(const Held &) = delete;

    private:
        RtosLock &lock_;
    };

private:
    std::mutex mutex_;
};
