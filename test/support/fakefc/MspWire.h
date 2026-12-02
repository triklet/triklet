#pragma once

#include <stddef.h>
#include <stdint.h>

#include "MspPort.h"

class MspWireFc;

// The suite's FC wire, behind Msp's port functions: one global, reset per
// test. It is a queue in and a tape out: a test states what the client will
// read and reads back what it wrote. A fake FC on the wire parses each request
// instead and answers onto the same queue.
struct MspWire
{
    uint8_t in[512];
    uint16_t inLen = 0;
    uint16_t inNext = 0;
    uint8_t out[256];
    uint16_t outLen = 0;
    bool refuse = false;

    // Set by an MspWireFc for its lifetime.
    MspWireFc *fc = nullptr;

    // One frame for the reader, after whatever it has not read yet. A frame
    // that does not fit is dropped whole, never cut.
    void push(const uint8_t *data, size_t len);
};

extern MspWire mspWire;
