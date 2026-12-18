#pragma once

#include <stdint.h>

struct ControlSample
{
    static const uint8_t kMaxChannels = 18;

    static const uint8_t kFirstAuxIndex = 4;

    static const uint8_t kMaxAux = kMaxChannels - kFirstAuxIndex;

    uint16_t values[kMaxChannels];
    uint8_t count;
    bool valid;
    uint32_t epoch;

    ControlSample()
        : values(), count(0), valid(false), epoch(0) {}

    bool aux(uint8_t auxNumber, uint16_t &out) const
    {
        if (auxNumber == 0)
        {
            return false;
        }
        const uint16_t index = (uint16_t)(kFirstAuxIndex + auxNumber - 1);
        if (index >= count || index >= kMaxChannels)
        {
            return false;
        }
        out = values[index];
        return true;
    }
};
