#pragma once

#include "Queue.h"

// Queue's Port, bound once per build: a locked ring natively, a
// FreeRTOS queue over owned storage on the device.

#if defined(CB_NATIVE)

#include "RingPort.h"

template <typename Record, size_t Depth>
using RtosQueue = Queue<Record, Depth, RingPort>;

template <typename Record>
using RtosSnapshot = Snapshot<Record, RingPort>;

#else

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

template <typename Record, size_t Depth>
class FreeRtosPort
{
public:
    void begin() { handle_ = xQueueCreateStatic(Depth, sizeof(Record), storage_, &control_); }

    bool send(const Record &r) { return handle_ != nullptr && xQueueSend(handle_, &r, 0) == pdTRUE; }

    bool receive(Record &out, uint32_t waitTicks)
    {
        return handle_ != nullptr && xQueueReceive(handle_, &out, (TickType_t)waitTicks) == pdTRUE;
    }

    void overwrite(const Record &r)
    {
        static_assert(Depth == 1, "only a queue of one is overwritten");
        if (handle_ != nullptr)
        {
            (void)xQueueOverwrite(handle_, &r);
        }
    }

    bool peek(Record &out) const { return handle_ != nullptr && xQueuePeek(handle_, &out, 0) == pdTRUE; }

    // Lock-free, for a polling consumer: the ISR variant reads the count without the lock.
    bool waiting() const { return handle_ != nullptr && uxQueueMessagesWaitingFromISR(handle_) > 0; }

private:
    uint8_t storage_[Depth * sizeof(Record)];
    StaticQueue_t control_;
    QueueHandle_t handle_ = nullptr;
};

template <typename Record, size_t Depth>
using RtosQueue = Queue<Record, Depth, FreeRtosPort>;

template <typename Record>
using RtosSnapshot = Snapshot<Record, FreeRtosPort>;

#endif
