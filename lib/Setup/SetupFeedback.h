#pragma once

#include <stdint.h>

#include "OsdFormatter.h"
#include "SetupEntry.h"

class SetupFeedback
{
public:
    static const uint32_t kRejectionShowMs = 3000;

    void outcome(const SetupOutcome &o, uint32_t now);

    bool show(uint8_t pumps, uint32_t now, OsdElements &out);

private:
    bool showing_ = false;
    OsdSetupRejection token_ = OsdSetupRejection::Late;
    uint32_t since_ = 0;
};
