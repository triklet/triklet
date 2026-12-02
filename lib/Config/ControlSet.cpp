#include "ControlSet.h"

#include "ControlCatalogue.h"

namespace
{

bool sameLayout(const SelectorLayout &a, const SelectorLayout &b)
{
    if (a.regions != b.regions)
        return false;
    for (uint8_t r = 0; r < a.regions; r++)
    {
        if (a.modes[r] != b.modes[r])
            return false;
    }
    return true;
}

// The document's geometry as the evaluators take it. The hysteresis and the
// minimum spacing between presses are fixed, so neither is stored. A
// Selector's layout is resolved here from the enabled set; the evaluator never
// reads the set.
ControlEvaluator::Config configOf(const ControlConfig &c, uint16_t enabledModes)
{
    ControlEvaluator::Config cfg;
    cfg.aux = c.aux;
    cfg.range = c.range;
    cfg.boundaryUs = c.boundaryUs;
    cfg.boundary2Us = c.boundary2Us;
    cfg.layout = selectorLayout(enabledModes, c.cycleLow);
    return cfg;
}

} // namespace

bool sameControl(const ControlConfig &a, uint16_t aModes, const ControlConfig &b, uint16_t bModes)
{
    if (a.kind != b.kind || a.aux != b.aux)
    {
        return false;
    }
    switch (a.kind)
    {
    case ControlKind::Trigger:
    case ControlKind::Switch:
        return a.range.min == b.range.min && a.range.max == b.range.max;
    case ControlKind::Selector: {
        const SelectorLayout la = selectorLayout(aModes, a.cycleLow);
        const SelectorLayout lb = selectorLayout(bModes, b.cycleLow);
        if (!sameLayout(la, lb) || a.boundaryUs != b.boundaryUs)
            return false;
        return la.regions < 3 || a.boundary2Us == b.boundary2Us;
    }
    }
    return false;
}

// live_() value-initialises: no evaluator until configure().
ControlSet::ControlSet()
    : trigger_(), switch_(), selector_(), live_(), stored_(), storedModes_(0), configured_(false)
{
}

ControlEvaluator *ControlSet::evaluatorFor(uint8_t action, const ControlConfig &c)
{
    if (!c.assigned() || !kindPermittedFor(c.kind, (ControlAction)action))
    {
        return nullptr;
    }
    switch (c.kind)
    {
    case ControlKind::Trigger:
        return &trigger_[action];
    case ControlKind::Switch:
        return &switch_[action];
    case ControlKind::Selector:
        return &selector_[action];
    }
    return nullptr;
}

void ControlSet::configure(const BridgeConfig &bridge)
{
    for (uint8_t a = 0; a < kActions; a++)
    {
        const ControlConfig &c = controlOf(bridge, (ControlAction)a);
        if (configured_ && sameControl(c, bridge.enabledModes, stored_[a], storedModes_))
        {
            continue;
        }
        stored_[a] = c;

        // Configuring re-baselines, so only a changed control. An
        // action that became unassigned, or whose kind it may not take, stops
        // being read; its evaluator is reconfigured if ever chosen again.
        live_[a] = evaluatorFor(a, c);
        if (live_[a] != nullptr)
        {
            live_[a]->configure(configOf(c, bridge.enabledModes));
        }
    }
    storedModes_ = bridge.enabledModes;
    configured_ = true;
}

void ControlSet::update(const ControlSample &s, uint32_t now, ControlEvent out[kActions])
{
    for (uint8_t a = 0; a < kActions; a++)
    {
        out[a] = live_[a] != nullptr ? live_[a]->update(s, now) : ControlEvent();
    }
}

void ControlSet::rebaseline()
{
    for (uint8_t a = 0; a < kActions; a++)
    {
        if (live_[a] != nullptr)
        {
            live_[a]->rebaseline();
        }
    }
}

bool ControlSet::reading(ControlAction a, ControlReading &out) const
{
    const ControlEvaluator *e = live_[(uint8_t)a];
    if (e == nullptr)
    {
        return false;
    }
    out = e->reading();
    return true;
}
