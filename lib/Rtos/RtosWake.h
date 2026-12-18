#pragma once

#include <stdint.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "RtosWord.h"

class RtosWake
{
public:
    void bind() { task_.set(xTaskGetCurrentTaskHandle()); }

    bool bound() const { return task_.get() != nullptr; }

    void wake()
    {
        const TaskHandle_t task = task_.get();
        if (task != nullptr)
        {
            xTaskNotifyGive(task);
        }
    }

    void wait(uint32_t ms) { (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(ms)); }

private:
    RtosWord<TaskHandle_t> task_{nullptr};
};
