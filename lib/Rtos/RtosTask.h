#pragma once

#include <stdint.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "RtosWord.h"

// A task pinned to `core` that is never deleted; true when it was created.
inline bool rtosStartTask(void (*entry)(void *), const char *name, uint32_t stackBytes, void *arg,
                          uint32_t priority, int core)
{
    return xTaskCreatePinnedToCore(entry, name, stackBytes, arg, priority, nullptr, core) == pdPASS;
}

// The calling task gives up the core for `ms`, rounded down to whole ticks.
inline void rtosSleepMs(uint32_t ms)
{
    vTaskDelay(pdMS_TO_TICKS(ms));
}

// The calling task stops here for good, after saying so through `parked`.
[[noreturn]] inline void rtosPark(RtosWord<bool> &parked)
{
    parked.set(true);
    for (;;)
    {
        vTaskDelay(portMAX_DELAY);
    }
}
