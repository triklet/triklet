#pragma once

#include <stdint.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "RtosWord.h"

// One task that waits, and any task that wakes it early. A wake given while
// the task is busy is kept, so its next wait returns at once.
class RtosWake
{
public:
    // On the waiting task, before anything can wake it.
    void bind() { task_.set(xTaskGetCurrentTaskHandle()); }

    // True once the waiting task has bound.
    bool bound() const { return task_.get() != nullptr; }

    // From any task; nothing until the waiting task has bound.
    void wake()
    {
        const TaskHandle_t task = task_.get();
        if (task != nullptr)
        {
            xTaskNotifyGive(task);
        }
    }

    // On the waiting task: returns on a wake or after `ms`. Wakes given
    // meanwhile count as one.
    void wait(uint32_t ms) { (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(ms)); }

private:
    RtosWord<TaskHandle_t> task_{nullptr};
};
