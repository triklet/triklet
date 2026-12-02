#pragma once

#include <stdint.h>

// The minimum spacing between commands from one control. A command inside the
// window is discarded, never queued: a late command no longer matches the
// pilot's input. One instance per control, shared by all its crossings.
class MinInterval
{
public:
    static const uint32_t kDefaultMs = 400;

    // No spacing, for a caller that holds a shared window itself.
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
