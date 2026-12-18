#pragma once

#include <stdint.h>

class SetupButton
{
public:
    static const uint32_t kSampleMs = 25;
    static const uint32_t kPressMs = 50;
    static const uint8_t kReleaseSamples = 2;

    bool update(bool asserted, uint32_t now);

private:
    bool pressing_ = false;
    bool fired_ = false;
    uint8_t released_ = 0;
    uint32_t since_ = 0;
};
