#pragma once

#include "ConfigDocument.h"

class ConfigDefaults
{
public:
    static ConfigDocument make(const PairSet &paired);

    static CameraConfig makeCamera(uint8_t slot, const ConfigDocument &others);
};
