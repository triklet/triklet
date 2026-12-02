#pragma once

#include <stdint.h>

#include "ArmedReading.h"
#include "ControlSample.h"

// What FcLink reads from an identified FC, whatever produces it.

// The controls' input, and whether it may drive the camera.
class ControlInput
{
public:
    virtual ~ControlInput() {}

    // At most one per completed poll. False when this poll produced none.
    virtual bool takeSample(ControlSample &out) = 0;

    virtual bool qualified() const = 0;
};

// One armed reading per request, by a deadline. Retiring drops any result.
class ArmedAuthority
{
public:
    virtual ~ArmedAuthority() {}

    virtual void requestArmedReading(uint32_t deadline) = 0;
    virtual void retireArmedReading() = 0;
    virtual bool takeArmedReading(ArmedReading &out) = 0;
};
