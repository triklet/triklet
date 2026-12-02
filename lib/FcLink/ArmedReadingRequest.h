#pragma once

#include <stdint.h>

#include "ArmedReading.h"
#include "MspClient.h"

// One arming reading for one Setup request: open until resolved, then ready
// until taken. Shared by both control polls.
//
// A new request or a retire drops an untaken result, and a reply still due to
// an earlier request is discarded when it lands, so only a transaction issued
// after the open request answers it. Silence is retried under the post-terminal
// rule while an attempt can start before the deadline; any answer, '!'
// included, is final.
struct ArmedReadingRequest
{
    ArmedReadingRequest()
        : open_(false), ready_(false), discard_(false), deadline_(0),
          result_(ArmedReading::Unknown) {}

    // deadline: the Setup request's validation bound.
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

    // Unsent at the deadline: resolves Unknown rather than going out for
    // nobody.
    void expire(uint32_t now)
    {
        if (open_ && (int32_t)(now - deadline_) >= 0)
        {
            resolve(ArmedReading::Unknown);
        }
    }

    // decoded is Unknown unless positive. Still open afterwards: sent again at
    // the next boundary.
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

    // The FC is gone: an open request resolves Unknown and no reply still due
    // reaches it.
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
