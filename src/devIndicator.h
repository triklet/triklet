#pragma once

#include <stdint.h>

// Lit at BOOT, before the first pass.
void indicatorBegin();

// Re-derives the pattern from the mode, conditions and Setup-entry window.
void indicatorUpdate(uint32_t now);
