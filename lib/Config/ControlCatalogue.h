#pragma once

#include <stdint.h>

#include "ConfigDocument.h"

// One row per action, in enum order: where the document stores its control,
// the spelling the page's JSON and forms use, and the kinds it may take in the
// order a product offers them.
struct ControlActionRow
{
    const char *name;
    ControlConfig BridgeConfig::*control;
    const ControlKind *kinds;
    uint8_t kindCount;
};

// Null for a value that is no action.
const ControlActionRow *controlRow(ControlAction a);

// Record's control for a value that is no action.
const ControlConfig &controlOf(const BridgeConfig &b, ControlAction a);
ControlConfig &controlOf(BridgeConfig &b, ControlAction a);

// A kind's default positions: Trigger and Switch the top half of the axis; a
// Selector one boundary at 1500 us with two regions, or 1250 and 1750 us with
// three. Every position field is written, so the half a kind does not read
// holds defaults too.
ControlConfig controlKindDefaults(ControlKind kind, uint16_t enabledModes, uint8_t aux);

// A Selector boundary never set is 0, off the axis: each such boundary of `c`
// takes the Selector's default for `enabledModes`.
void fillSelectorBoundaries(ControlConfig &c, uint16_t enabledModes);
