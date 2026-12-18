#pragma once

#include <stdint.h>

#include "ConfigDocument.h"
#include "ControlEvaluator.h"
#include "ControlPolicy.h"
#include "ControlSample.h"
#include "SelectorEvaluator.h"
#include "SwitchEvaluator.h"

bool sameControl(const ControlConfig &a, uint16_t aModes, const ControlConfig &b, uint16_t bModes);

class ControlSet
{
public:
    static const uint8_t kActions = kControlActions;

    ControlSet();

    void configure(const BridgeConfig &bridge);

    void update(const ControlSample &s, uint32_t now, ControlEvent out[kActions]);

    void rebaseline();

    bool reading(ControlAction a, ControlReading &out) const;

private:
    ControlEvaluator *evaluatorFor(uint8_t action, const ControlConfig &c);

    ControlPolicy trigger_[kActions];
    SwitchEvaluator switch_[kActions];
    SelectorEvaluator selector_[kActions];

    ControlEvaluator *live_[kActions];
    ControlConfig stored_[kActions];
    uint16_t storedModes_;
    bool configured_;
};
