#pragma once

#include <stdint.h>

#include "ArmedReading.h"

// The standalone's host of the FC stage: the UART, the MSP client and the
// FcLink it builds. fcStageUpdate() drains the link every pass, like
// upstream's handleSerialIO(), so a transaction's bytes are drained every pass.

// BOOT; the link then runs in RUN and SETUP alike.
void fcLinkBegin();

void fcLinkUpdate(uint32_t now);

// The bridge side's rate; the FC's port setting is not known.
uint32_t fcLinkBaud();

void fcLinkRequestArmedReading(uint32_t deadline);
bool fcLinkTakeArmedReading(ArmedReading &out);

#if defined(CB_MAINT_BENCH)
class Print;

// The link's own port, lent to bench images so they need no second driver on
// the same pads. A Print, so begin(), end() and pins stay the link's.
Print &fcLinkBenchOut();
#endif
