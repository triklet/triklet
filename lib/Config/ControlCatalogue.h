#pragma once

#include <stdint.h>

#include "ConfigDocument.h"

struct ControlActionRow
{
    const char *name;
    ControlConfig BridgeConfig::*control;
    const ControlKind *kinds;
    uint8_t kindCount;
};

const ControlActionRow *controlRow(ControlAction a);

const ControlConfig &controlOf(const BridgeConfig &b, ControlAction a);
ControlConfig &controlOf(BridgeConfig &b, ControlAction a);

ControlConfig controlKindDefaults(ControlKind kind, uint16_t enabledModes, uint8_t aux);

void fillSelectorBoundaries(ControlConfig &c, uint16_t enabledModes);
