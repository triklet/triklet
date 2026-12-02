#pragma once

#include <stdint.h>

#include "CameraBond.h"

// A client per camera, so a reconnect keeps its attribute table and skips
// discovery. Still one link at a time.
static const uint8_t kCameraClients = 2;

class ClientTables
{
public:
    ClientTables()
        : slots_(), clock_(0) {}

    // The client holding `b`'s table, else the least recently connected. A
    // failed dial changes nothing, so its retry costs no other camera its
    // table.
    uint8_t pick(const BleBond &b) const
    {
        uint8_t oldest = 0;
        for (uint8_t i = 0; i < kCameraClients; i++)
        {
            if (holds(i, b))
            {
                return i;
            }
            if (slots_[i].used < slots_[oldest].used)
            {
                oldest = i;
            }
        }
        return oldest;
    }

    bool holds(uint8_t i, const BleBond &b) const { return slots_[i].used != 0 && slots_[i].of == b; }

    void connected(uint8_t i, const BleBond &b)
    {
        slots_[i].of = b;
        slots_[i].used = ++clock_;
    }

private:
    struct Slot
    {
        BleBond of;
        uint32_t used; // the clock at its last completed connect; 0 holds nothing
    };
    Slot slots_[kCameraClients];
    uint32_t clock_;
};
