#pragma once

#include <stdint.h>

#include "ControlEvaluator.h"

// The Switch and the Trigger: one RangeEvaluator latch with a PushButton on
// each crossing; a derived kind names what each crossing emits. A position
// found at a baseline is adopted with no command.
//
// One MinInterval per control spans both crossings (the PushButtons use
// kNoSpacing). An unnamed crossing (None) re-arms but does not spend it.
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

    // Read in configure() only. Either may be None, an unnamed crossing.
    virtual ControlEvent enteringEvent(const Config &cfg) const = 0;
    virtual ControlEvent leavingEvent(const Config &cfg) const = 0;

private:
    void baseline(const ControlSample &s);
    ControlEvent applySample(const ControlSample &s, uint32_t now);

    uint8_t aux_; // the only Config field read after configure()
    RangeEvaluator range_;
    PushButton enter_;
    PushButton leave_;
    MinInterval spacing_; // one per control
    ControlEvent entering_;
    ControlEvent leaving_;
    uint32_t epoch_;
    bool haveEpoch_;
};
