#pragma once

#include <stdint.h>

#include "ArmedReading.h"
#include "ControlSample.h"

class ControlInput
{
public:
    virtual ~ControlInput() {}

    virtual bool takeSample(ControlSample &out) = 0;

    virtual bool qualified() const = 0;
};

class ArmedAuthority
{
public:
    virtual ~ArmedAuthority() {}

    virtual void requestArmedReading(uint32_t deadline) = 0;
    virtual void retireArmedReading() = 0;
    virtual bool takeArmedReading(ArmedReading &out) = 0;
};
