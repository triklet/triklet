#pragma once

#include <stdint.h>

// One MSP_RC reading, as an FC adapter publishes it to the controls.

struct ControlSample
{
    // Bounds the buffer; count comes from the response length.
    static const uint8_t kMaxChannels = 18;

    // AUX1 is the fifth channel.
    static const uint8_t kFirstAuxIndex = 4;

    // The highest AUX the buffer holds.
    static const uint8_t kMaxAux = kMaxChannels - kFirstAuxIndex;

    uint16_t values[kMaxChannels];
    uint8_t count;
    bool valid;     // per sample, not a mode flag
    uint32_t epoch; // a new epoch re-baselines without a press

    ControlSample()
        : values(), count(0), valid(false), epoch(0) {}

    // False when the frame is too short for the channel.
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
