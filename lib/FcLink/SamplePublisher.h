#pragma once

#include <stdint.h>

#include "ControlSample.h"

class SamplePublisher
{
public:
    SamplePublisher()
        : pending_(), havePending_(false), epoch_(0), publishing_(false) {}

    void redetected() { publishing_ = false; }

    void publish(const ControlSample &s)
    {
        if (s.valid && !publishing_)
        {
            epoch_++;
        }
        publishing_ = s.valid;
        pending_ = s;
        pending_.epoch = epoch_;
        havePending_ = true;
    }

    bool take(ControlSample &out)
    {
        if (!havePending_)
        {
            return false;
        }
        out = pending_;
        havePending_ = false;
        return true;
    }

private:
    ControlSample pending_;
    bool havePending_;
    uint32_t epoch_;
    bool publishing_;
};
