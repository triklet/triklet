// The MSP transaction deadline a product runs MspClient under: about 10x the
// slowest reply (INAV MODE_RANGES, ~23 ms), to leave margin for FC load.
// FcLink's continuity-loss threshold counts these deadlines. Include it from
// sources only, so a host that defines its own deadline can.
#pragma once

#include <stdint.h>

const uint32_t kMspDeadlineMs = 250;
