#pragma once

#include <stdint.h>

#include "ControlEvaluator.h"
#include "StableLevel.h"

class EdgePairEvaluator : public ControlEvaluator
{
public:
    void configure(const Config &cfg) final;
    ControlEvent update(const ControlSample &s, uint32_t now) final;
    bool active() const final { return range_.active(); }
    void rebaseline() final;

    ControlReading reading() const final
    {
        ControlReading r;
        r.thresholds = range_.thresholds();
        r.active = range_.active();
        r.region = r.active ? 1 : 0;
        r.baselined = haveEpoch_;
        return r;
    }

protected:
    EdgePairEvaluator();

    virtual ControlEvent enteringEvent(const Config &cfg) const = 0;
    virtual ControlEvent leavingEvent(const Config &cfg) const = 0;

private:
    void baseline(const ControlSample &s);
    ControlEvent applySample(const ControlSample &s, uint32_t now);

    uint8_t aux_;
    RangeEvaluator range_;
    StableLevel<bool> inRange_;
    MinInterval spacing_;
    ControlEvent entering_;
    ControlEvent leaving_;
    uint32_t epoch_;
    bool haveEpoch_;
};
