#pragma once

#include <stdint.h>

#include "MspClient.h"
#include "OsdOutbound.h"
#include "OsdWriteOutcome.h"

// The MSP every product needs from an identified FC besides identification:
// the capability probe, once per detection, and the OSD text write, one at a
// time. FcExchange decides when each goes. A firmware is its probe, its
// write command and its encoder.
class FcDialect
{
public:
    void redetected();

    // False until positively established, so a dialect still probing answers
    // false.
    bool osdCapable() const { return osdCapable_; }

    // Refused while one is pending. The slot is the platform's zero-based
    // index; an unknown slot is refused.
    bool submitOsdText(uint8_t slot, const char *text) { return osd_.submit(encode_, slot, text); }
    bool takeOsdWriteOutcome(OsdWriteOutcome &out) { return osd_.take(out); }

    bool probePending() const { return !probed_; }
    void sendProbe(uint32_t now) { msp_.request(probe_, now); }
    void probeEnded(MspClient::Outcome o);

    bool osdQueued() const { return osd_.queued; }
    void sendOsdText(uint32_t now);
    void osdEnded(MspClient::Outcome o) { osd_.resolve(o); }

private:
    // Only the two dialects below build one, so no other write is sent.
    friend class BetaflightDialect;
    friend class InavDialect;

    static const uint16_t kNoProbe = 0;

    FcDialect(MspClient &msp, uint16_t probe, uint16_t write, OsdOutbound::Encoder encode);

    MspClient &msp_;
    const uint16_t probe_;
    const uint16_t write_;
    const OsdOutbound::Encoder encode_;
    bool probed_;
    bool osdCapable_;
    OsdOutbound osd_;
};

// No probe exists; the version floor is the whole test.
class BetaflightDialect : public FcDialect
{
public:
    explicit BetaflightDialect(MspClient &msp);
};

// A missing or error reply to the probe means the target was built without
// USE_PROGRAMMING_FRAMEWORK, and is the trigger rather than a fault.
class InavDialect : public FcDialect
{
public:
    explicit InavDialect(MspClient &msp);
};
