#pragma once

#include <stdint.h>

#include "EdgePairEvaluator.h"

class SwitchEvaluator : public EdgePairEvaluator
{
public:
    SwitchEvaluator();
    explicit SwitchEvaluator(const Config &cfg);

protected:
    ControlEvent enteringEvent(const Config &) const override
    {
        return ControlEvent(ControlEventKind::Enter);
    }

    ControlEvent leavingEvent(const Config &) const override
    {
        return ControlEvent(ControlEventKind::Leave);
    }
};
