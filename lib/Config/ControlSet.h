#pragma once

#include <stdint.h>

#include "ConfigDocument.h"
#include "ControlEvaluator.h"
#include "ControlPolicy.h"
#include "ControlSample.h"
#include "SelectorEvaluator.h"
#include "SwitchEvaluator.h"

// Whether a control changed, compared only on what its kind's evaluator reads.
// A Selector also compares the enabled modes, which shape its regions.
bool sameControl(const ControlConfig &a, uint16_t aModes, const ControlConfig &b, uint16_t bModes);

// One control per camera action, serving both RUN and SETUP. Storage is per
// action so that no two actions ever share an evaluator's sample count or
// press interval. A kind the action may not take (kindPermittedFor) is held
// unassigned rather than coerced.
class ControlSet
{
public:
    static const uint8_t kActions = kControlActions;

    ControlSet();

    // Called every pass; re-baselines only the controls that changed.
    void configure(const BridgeConfig &bridge);

    // Indexed by ControlAction; None for an action with no live control.
    void update(const ControlSample &s, uint32_t now, ControlEvent out[kActions]);

    // Re-baseline every live control on its next qualified sample, emitting
    // nothing.
    void rebaseline();

    // False, `out` untouched, where the action has no live control.
    bool reading(ControlAction a, ControlReading &out) const;

private:
    // Null where the action is unassigned or may not take the stored kind.
    ControlEvaluator *evaluatorFor(uint8_t action, const ControlConfig &c);

    ControlPolicy trigger_[kActions];
    SwitchEvaluator switch_[kActions];
    SelectorEvaluator selector_[kActions];

    ControlEvaluator *live_[kActions];
    ControlConfig stored_[kActions];
    uint16_t storedModes_; // the enabled set the Selector's layout was built on
    bool configured_;
};
