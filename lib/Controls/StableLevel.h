#pragma once

#include <stdint.h>

template <typename T>
class StableLevel
{
public:
    explicit StableLevel(T level = T())
        : stable_(level), run_(level), count_(0) {}

    void baseline(T level)
    {
        stable_ = level;
        run_ = level;
        count_ = 0;
    }

    bool update(T level, bool sampleValid)
    {
        if (!sampleValid)
        {
            count_ = 0;
            return false;
        }
        if (count_ == 0 || level != run_)
        {
            run_ = level;
            count_ = 1;
            return false;
        }
        count_ = 2;
        if (run_ == stable_)
        {
            return false;
        }
        stable_ = run_;
        return true;
    }

    T value() const { return stable_; }

private:
    T stable_;
    T run_;
    uint8_t count_;
};
