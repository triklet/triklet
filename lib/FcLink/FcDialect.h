#pragma once

#include <stdint.h>

#include "MspClient.h"
#include "OsdOutbound.h"
#include "OsdWriteOutcome.h"

class FcDialect
{
public:
    void redetected();

    bool osdCapable() const { return probeState_ == ProbeState::Capable; }

    bool submitOsdText(uint8_t slot, const char *text) { return osd_.submit(encode_, slot, text); }
    bool takeOsdWriteOutcome(OsdWriteOutcome &out) { return osd_.take(out); }

    bool probeDue() const { return probeState_ == ProbeState::Pending; }
    void sendProbe(uint32_t now) { msp_.request(probe_, now); }
    bool probeEnded(MspClient::Outcome o);

    bool osdQueued() const { return osd_.queued; }
    void sendOsdText(uint32_t now);
    void osdEnded(MspClient::Outcome o) { osd_.resolve(o); }

private:
    friend class BetaflightDialect;
    friend class InavDialect;

    static const uint16_t kNoProbe = 0;

    enum class ProbeState : uint8_t
    {
        Pending,
        Capable,
        Incapable,
    };

    ProbeState initialProbeState() const { return probe_ == kNoProbe ? ProbeState::Capable : ProbeState::Pending; }

    FcDialect(MspClient &msp, uint16_t probe, uint16_t write, OsdOutbound::Encoder encode);

    MspClient &msp_;
    const uint16_t probe_;
    const uint16_t write_;
    const OsdOutbound::Encoder encode_;
    ProbeState probeState_;
    OsdOutbound osd_;
};

class BetaflightDialect : public FcDialect
{
public:
    explicit BetaflightDialect(MspClient &msp);
};

class InavDialect : public FcDialect
{
public:
    explicit InavDialect(MspClient &msp);
};
