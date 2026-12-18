#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "RtosQueue.h"

template <typename Record>
using CameraCell = RtosSnapshot<Record>;

template <typename Record, size_t Depth>
using CameraQueue = RtosQueue<Record, Depth>;

template <uint8_t Bytes>
struct CameraNotification
{
    uint8_t channel;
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

    void discard()
    {
        Record r;
        while (q_.receive(r, 0))
        {
        }
    }

private:
    CameraQueue<Record, Depth> q_;
};
