#pragma once

#include "FcLink.h"
#include "FcSources.h"
#include "MspWireFc.h"

// A product's own control input and armed reading, as the receiver wires them.
struct FakeInput : ControlInput
{
    bool isQualified = false;
    bool pending = false;
    ControlSample next = {};

    bool takeSample(ControlSample &out) override
    {
        if (!pending)
            return false;
        out = next;
        pending = false;
        return true;
    }
    bool qualified() const override { return isQualified; }
};

struct FakeArmed : ArmedAuthority
{
    uint32_t requests = 0;
    uint32_t deadline = 0;
    bool ready = false;
    ArmedReading result = ArmedReading::Unknown;

    void requestArmedReading(uint32_t d) override
    {
        requests++;
        deadline = d;
    }
    void retireArmedReading() override { ready = false; }
    bool takeArmedReading(ArmedReading &out) override
    {
        if (!ready)
            return false;
        out = result;
        ready = false;
        return true;
    }
};

// The receiver's wiring: FcLink over its own input and armed reading, with no
// poll, against the wire's FC.
struct OwnSourcesLink
{
    MspWireFc fc;
    MspClient msp;
    FakeInput input;
    FakeArmed armed;
    FcLink link;
    uint32_t now;

    explicit OwnSourcesLink(uint32_t deadlineMs)
        : fc(), msp(deadlineMs), input(), armed(), link(msp, 20, kStandaloneFcFloors, input, armed), now(0) {}

    void step()
    {
        now += 1;
        link.update(now);
    }
};
