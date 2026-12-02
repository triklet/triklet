#pragma once

#include <stdint.h>

// Retry is post-terminal, not periodic, with at most one transaction
// outstanding: a periodic retry would race the deadline.

class PostTerminalRetry
{
public:
    static const uint32_t kBackoffMs = 1000;

    PostTerminalRetry()
        : outstanding_(false), terminated_(false), terminatedAt_(0) {}

    bool tryStart(uint32_t now)
    {
        if (!mayStart(now))
            return false;
        outstanding_ = true;
        return true;
    }

    // Success clears the backoff.
    void terminated(uint32_t now, bool success)
    {
        outstanding_ = false;
        terminated_ = !success;
        terminatedAt_ = now;
    }

    bool mayStart(uint32_t now) const
    {
        if (outstanding_)
            return false;
        if (!terminated_)
            return true;
        return now - terminatedAt_ >= kBackoffMs;
    }

    bool outstanding() const { return outstanding_; }

    // What the device loop sleeps on; 0 when not backing off.
    uint32_t msUntilMayStart(uint32_t now) const
    {
        if (outstanding_ || !terminated_)
            return 0;
        const uint32_t waited = now - terminatedAt_;
        return waited >= kBackoffMs ? 0 : kBackoffMs - waited;
    }

private:
    bool outstanding_;
    bool terminated_;
    uint32_t terminatedAt_;
};
