#pragma once

#include <stdint.h>

#include "FcDialect.h"
#include "MspClient.h"
#include "MspControlPoll.h"

// Orders one firmware's transactions on the one MspClient: the dialect's
// probe first, then the poll. At a poll boundary an armed reading the poll owes
// goes first, then a queued OSD write, then the poll once due, so neither is
// ever inside a poll and neither waits a period. With no poll, a write goes
// when the client is free.
class FcExchange
{
public:
    // poll may be null.
    FcExchange(MspClient &msp, FcDialect &dialect, MspControlPoll *poll);

    void redetected();
    void update(uint32_t now);

    FcDialect &dialect() { return dialect_; }
    const FcDialect &dialect() const { return dialect_; }

private:
    enum class Turn : uint8_t
    {
        Poll,
        Probe,
        ArmedReading,
        OsdWrite,
    };

    void issue(uint32_t now);
    void ended(const MspClient::Reply &r, uint32_t now);

    MspClient &msp_;
    FcDialect &dialect_;
    MspControlPoll *const poll_;

    // Who the client is held for: the transaction in flight, or one held
    // through the retry backoff.
    Turn turn_;
};
