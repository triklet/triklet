#pragma once

#include <stdint.h>

class MinInterval
{
public:
    static const uint32_t kDefaultMs = 400;

    static const uint32_t kNone = 0;

    explicit MinInterval(uint32_t ms = kDefaultMs)
        : ms_(ms), haveAdmitted_(false), lastAt_(0) {}

    bool admit(uint32_t now)
    {
        if (haveAdmitted_ && now - lastAt_ < ms_)
        {
            return false;
        }
        haveAdmitted_ = true;
        lastAt_ = now;
        return true;
    }

private:
    uint32_t ms_;
    bool haveAdmitted_;
    uint32_t lastAt_;
};
