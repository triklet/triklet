#include "loopStats.h"

#include <esp_task_wdt.h>

namespace
{
LoopStats gPublished = {0, 0};
uint32_t gSecondStart = 0;
uint32_t gLastPass = 0;
uint16_t gPasses = 0;
uint16_t gWorstGap = 0;

} // namespace

void loopNotePass(uint32_t now)
{
    if (gLastPass != 0)
    {
        const uint32_t gap = now - gLastPass;
        if (gap > gWorstGap)
        {
            gWorstGap = gap > 0xFFFFu ? 0xFFFFu : (uint16_t)gap;
        }
    }
    gLastPass = now;
    if (gPasses < 0xFFFFu)
    {
        gPasses++;
    }
    if (gSecondStart == 0)
    {
        gSecondStart = now;
    }
    else if ((int32_t)(now - gSecondStart) >= 1000)
    {
        gPublished.passesPerSecond = gPasses;
        gPublished.worstGapMs = gWorstGap;
        gPasses = gWorstGap = 0;
        gSecondStart = now;
    }
}

LoopStats loopStats()
{
    return gPublished;
}

void loopFeedWatchdog()
{
    extern bool loopTaskWDTEnabled;
    if (loopTaskWDTEnabled)
    {
        esp_task_wdt_reset();
    }
}
