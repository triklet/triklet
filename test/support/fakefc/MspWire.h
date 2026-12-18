#pragma once

#include <stddef.h>
#include <stdint.h>

#include "MspPort.h"

class MspWireFc;

struct MspWire
{
    uint8_t in[512];
    uint16_t inLen = 0;
    uint16_t inNext = 0;
    uint8_t out[256];
    uint16_t outLen = 0;
    bool refuse = false;

    MspWireFc *fc = nullptr;

    void push(const uint8_t *data, size_t len);
};

extern MspWire mspWire;
