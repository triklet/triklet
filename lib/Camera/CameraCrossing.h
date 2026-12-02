#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "RtosQueue.h"

// What crosses between the loop and the camera task. The one header in
// lib/Camera that names the Rtos queue, which also compiles natively.
template <typename Record>
using CameraCell = RtosSnapshot<Record>;

template <typename Record, size_t Depth>
using CameraQueue = RtosQueue<Record, Depth>;

// One notification's bytes, queued raw on the stack's task and parsed on the
// loop.
template <uint8_t Bytes>
struct CameraNotification
{
    uint8_t channel; // the driver's numbering of what notified
    uint8_t len;
    uint8_t data[Bytes];
};

template <uint8_t Bytes, size_t Depth>
class CameraNotifications
{
public:
    typedef CameraNotification<Bytes> Record;
    static const uint8_t kBytes = Bytes;

    void begin() { q_.begin(); }

    // Dropped when full or oversized; the next notification carries the value
    // again.
    bool push(uint8_t channel, const uint8_t *data, size_t len)
    {
        if (len == 0 || len > Bytes)
        {
            return false;
        }
        Record r;
        r.channel = channel;
        r.len = (uint8_t)len;
        memcpy(r.data, data, len);
        return q_.send(r);
    }

    bool take(Record &out) { return q_.receive(out, 0); }

    void discard() // what the queue holds from the last link
    {
        Record r;
        while (q_.receive(r, 0))
        {
        }
    }

private:
    CameraQueue<Record, Depth> q_;
};
