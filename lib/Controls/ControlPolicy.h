#pragma once

#include <stdint.h>

#include "EdgePairEvaluator.h"

class ControlPolicy : public EdgePairEvaluator
{
public:
    ControlPolicy();
    explicit ControlPolicy(const Config &cfg);

protected:
    ControlEvent enteringEvent(const Config &) const override
    {
        return ControlEvent(ControlEventKind::Press);
    }

    ControlEvent leavingEvent(const Config &) const override
    {
        return ControlEvent();
    }
};
