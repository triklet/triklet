#pragma once

#include "ConfigDocument.h"

// The one source of defaults, shared by first boot, loss and Factory Reset.
class ConfigDefaults
{
public:
    // Video only, all controls Unassigned, OSD on, network "triklet", one entry
    // per paired camera in slot order.
    static ConfigDocument make(const PairSet &paired);

    // Named Camera n / CAMn, n the lowest of 1..8 not taken in `others`. The
    // caller sets the rank.
    static CameraConfig makeCamera(uint8_t slot, const ConfigDocument &others);
};
