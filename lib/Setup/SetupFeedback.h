#pragma once

#include <stdint.h>

#include "OsdFormatter.h"
#include "SetupEntry.h"

// The Setup-entry feedback in RUN: the gesture's progress, or SetupEntry's
// rejection for kRejectionShowMs, in place of the camera's elements.
class SetupFeedback
{
public:
    static const uint32_t kRejectionShowMs = 3000;

    // An acceptance clears a rejection still showing.
    void outcome(const SetupOutcome &o, uint32_t now);

    // False where RUN's normal content shows. Progress shows over a rejection.
    bool show(uint8_t pumps, uint32_t now, OsdElements &out);

private:
    bool showing_ = false;
    OsdSetupRejection token_ = OsdSetupRejection::Late;
    uint32_t since_ = 0;
};
