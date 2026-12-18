#pragma once

#include <stdint.h>

class EscalatingBackoff
{
public:
    EscalatingBackoff(uint32_t baseMs, uint32_t ceilingMs)
        : baseMs_(baseMs), ceilingMs_(ceilingMs), failures_(0), dueAt_(0), immediate_(true) {}

    void reset()
    {
        failures_ = 0;
        immediate_ = true;
    }

    void failed(uint32_t now)
    {
        if (failures_ < 31)
            failures_++;
        uint32_t interval = baseMs_;
        for (uint8_t i = 1; i < failures_ && interval < ceilingMs_; i++)
            interval <<= 1;
        if (interval > ceilingMs_)
            interval = ceilingMs_;
        dueAt_ = now + interval;
        immediate_ = false;
    }

    void hold(uint32_t now)
    {
        dueAt_ = now + baseMs_;
        immediate_ = false;
    }

    bool due(uint32_t now) const
    {
        return immediate_ || (int32_t)(now - dueAt_) >= 0;
    }

    uint8_t failures() const { return failures_; }

private:
    uint32_t baseMs_;
    uint32_t ceilingMs_;
    uint8_t failures_;
    uint32_t dueAt_;
    bool immediate_;
};
