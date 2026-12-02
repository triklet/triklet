#pragma once

#include <stdint.h>

// Passes in the last whole second, and the longest gap between two in ms.
struct LoopStats
{
    uint16_t passesPerSecond;
    uint16_t worstGapMs;
};

void loopNotePass(uint32_t now);
LoopStats loopStats();
