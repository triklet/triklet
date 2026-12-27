#pragma once

#include <stdint.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "RtosWord.h"

inline bool rtosStartTask(void (*entry)(void *), const char *name, uint32_t stackBytes, void *arg,
                          uint32_t priority, int core)
{
    return xTaskCreatePinnedToCore(entry, name, stackBytes, arg, priority, nullptr, core) == pdPASS;
}

inline void rtosSleepMs(uint32_t ms)
{
    vTaskDelay(pdMS_TO_TICKS(ms));
}

[[noreturn]] inline void rtosPark()
{
    for (;;)
    {
        vTaskDelay(portMAX_DELAY);
    }
}

[[noreturn]] inline void rtosPark(RtosWord<bool> &parked)
{
    parked.set(true);
    rtosPark();
}
