#include "ControlCatalogue.h"

#include <iterator>

#include "ControlEvaluator.h"

namespace
{

const ControlKind kRecordKinds[] = {ControlKind::Trigger, ControlKind::Switch};
const ControlKind kModeKinds[] = {ControlKind::Trigger, ControlKind::Selector};
const ControlKind kSwitchCameraKinds[] = {ControlKind::Trigger};

const ControlActionRow kRows[] = {
    {"record", &BridgeConfig::record, kRecordKinds, (uint8_t)std::size(kRecordKinds)},
    {"mode", &BridgeConfig::mode, kModeKinds, (uint8_t)std::size(kModeKinds)},
    {"switchCamera", &BridgeConfig::switchCamera, kSwitchCameraKinds, (uint8_t)std::size(kSwitchCameraKinds)},
};
static_assert(std::size(kRows) == kControlActions, "one row per action, in enum order");

} // namespace

const ControlActionRow *controlRow(ControlAction a)
{
    return (uint8_t)a < kControlActions ? &kRows[(uint8_t)a] : nullptr;
}

const ControlConfig &controlOf(const BridgeConfig &b, ControlAction a)
{
    const ControlActionRow *r = controlRow(a);
    return r != nullptr ? b.*r->control : b.record;
}

ControlConfig &controlOf(BridgeConfig &b, ControlAction a)
{
    const ControlActionRow *r = controlRow(a);
    return r != nullptr ? b.*r->control : b.record;
}

const char *controlActionName(ControlAction a)
{
    const ControlActionRow *r = controlRow(a);
    return r != nullptr ? r->name : "?";
}

bool kindPermittedFor(ControlKind kind, ControlAction action)
{
    const ControlActionRow *r = controlRow(action);
    for (uint8_t i = 0; r != nullptr && i < r->kindCount; i++)
    {
        if (r->kinds[i] == kind)
            return true;
    }
    return false;
}

ControlConfig controlKindDefaults(ControlKind kind, uint16_t enabledModes, uint8_t aux)
{
    ControlConfig c;
    c.kind = kind;
    c.aux = aux;
    // With two regions the second boundary is not read.
    const bool three = selectorLayout(enabledModes, true).regions == 3;
    c.boundaryUs = three ? kSelectorDefaultLowBoundaryUs : kSelectorDefaultBoundaryUs;
    c.boundary2Us = kSelectorDefaultBoundary2Us;
    return c;
}

void fillSelectorBoundaries(ControlConfig &c, uint16_t enabledModes)
{
    const ControlConfig d = controlKindDefaults(ControlKind::Selector, enabledModes, c.aux);
    if (c.boundaryUs == 0)
        c.boundaryUs = d.boundaryUs;
    if (c.boundary2Us == 0)
        c.boundary2Us = d.boundary2Us;
}
