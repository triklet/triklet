#pragma once

#include <stdint.h>

#include "Diagnostics.h"

void diagnosticsDerive(uint32_t now);

const Diagnostics &diagnostics();
