#pragma once

#include <stdint.h>

struct LoopStats
{
    uint16_t passesPerSecond;
    uint16_t worstGapMs;
};

void loopNotePass(uint32_t now);
LoopStats loopStats();

void loopFeedWatchdog();
