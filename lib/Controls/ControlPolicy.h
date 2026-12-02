#pragma once

#include <stdint.h>

#include "EdgePairEvaluator.h"

// The Trigger: entering the range is a press; leaving it only re-arms.

class ControlPolicy : public EdgePairEvaluator
{
public:
    // Not `= Config()`: Config's initializers are not usable here yet.
    ControlPolicy();
    explicit ControlPolicy(const Config &cfg);

protected:
    ControlEvent enteringEvent(const Config &) const override
    {
        return ControlEvent(ControlEventKind::Press);
    }

    // None does not spend the minimum interval, so a release cannot suppress
    // the next press.
    ControlEvent leavingEvent(const Config &) const override
    {
        return ControlEvent();
    }
};
