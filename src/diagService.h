#pragma once

#include <stdint.h>

#include "Diagnostics.h"

// Runs after every producer step and before the OSD; rules are in DiagDerive.
void diagnosticsDerive(uint32_t now);

// The one condition set every presentation reads.
const Diagnostics &diagnostics();
