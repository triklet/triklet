#pragma once

#include <stdint.h>

// The local Setup button, sampled every kSampleMs: one request per press, on
// ExpressLRS lib/BUTTON timing. kPressMs is debounce, not a long press.
class SetupButton
{
public:
    static const uint32_t kSampleMs = 25;
    static const uint32_t kPressMs = 50;
    static const uint8_t kReleaseSamples = 2;

    // True on the sample that qualifies a press.
    bool update(bool asserted, uint32_t now);

private:
    bool pressing_ = false;
    bool fired_ = false;
    uint8_t released_ = 0;
    uint32_t since_ = 0;
};
