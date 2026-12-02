#pragma once

#include <stdint.h>

// One pass: the board's button and indicator, the host's side of the FC link,
// then bridgePass with the host's three steps.
void pump(uint32_t now);
