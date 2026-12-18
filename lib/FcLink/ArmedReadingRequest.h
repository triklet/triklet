#pragma once

#include <stdint.h>

#include "ArmedReading.h"
#include "MspClient.h"

struct ArmedReadingRequest
{
    ArmedReadingRequest()
        : open_(false), ready_(false), discard_(false), deadline_(0),
          result_(ArmedReading::Unknown) {}

    void request(uint32_t deadline, bool inFlight)
    {
        retire(inFlight);
        open_ = true;
        deadline_ = deadline;
    }

    void retire(bool inFlight)
    {
        open_ = false;
        ready_ = false;
        discard_ = discard_ || inFlight;
    }

    bool open() const { return open_; }

    void expire(uint32_t now)
    {
        if (open_ && (int32_t)(now - deadline_) >= 0)
        {
            resolve(ArmedReading::Unknown);
        }
    }

    void terminated(MspClient::Outcome o, ArmedReading decoded, uint32_t now)
    {
        if (discard_)
        {
            discard_ = false;
            return;
        }
        const bool answered = (o == MspClient::Outcome::Answered || o == MspClient::Outcome::Rejected);
        if (!answered && (int32_t)(deadline_ - (now + PostTerminalRetry::kBackoffMs)) > 0)
        {
            return;
        }
        resolve(decoded);
    }

    void redetected()
    {
        discard_ = false;
        if (open_)
        {
            resolve(ArmedReading::Unknown);
        }
    }

    bool take(ArmedReading &out)
    {
        if (!ready_)
        {
            return false;
        }
        out = result_;
        ready_ = false;
        return true;
    }

private:
    void resolve(ArmedReading r)
    {
        open_ = false;
        ready_ = true;
        result_ = r;
    }

    bool open_;
    bool ready_;
    bool discard_;
    uint32_t deadline_;
    ArmedReading result_;
};
