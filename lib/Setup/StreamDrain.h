#pragma once

#include <stddef.h>
#include <stdint.h>

// A radio stall must not be fatal to the channel. AsyncTCP closes a client
// whose data goes unacknowledged for CONFIG_ASYNC_TCP_MAX_ACK_TIME (5000 ms).
// SoftAP with a station beside a BLE link is Espressif's C1 class, "supported
// but the performance is unstable". Three times the default, to ride out such
// a stall.
constexpr uint32_t kSseAckTimeoutMs = 15000;

// How long a superseded stream has to take its notice; a station that has gone
// never acks. Shorter than the page's STALE_MS (3 s), because until the old
// stream goes, streamTick() holds the frames back from the new one.
constexpr uint32_t kSupersededAckMs = 2000;

// AsyncTCP's ack timeout runs only while its last send is newer than its last
// ack, and streamTick() sends a stream nothing new until it drains: a client
// that acked part of a frame and went is never timed out by it. So each
// stream's poll also times it out once a frame has waited its limit without
// the stream draining.
struct StreamDrain
{
    uint32_t drainedMs;
    uint32_t limitMs;

    // A new stream: the newest stream's limit, from `now`.
    void open(uint32_t now)
    {
        drainedMs = now;
        limitMs = kSseAckTimeoutMs;
    }

    // A newer stream has superseded this one: the shorter limit, from its
    // notice.
    void supersede(uint32_t now)
    {
        drainedMs = now;
        limitMs = kSupersededAckMs;
    }

    // One poll, with `waiting` packets still queued. An empty queue starts the
    // limit again; true: time the stream out.
    bool poll(uint32_t now, size_t waiting)
    {
        if (waiting == 0)
        {
            drainedMs = now;
            return false;
        }
        return now - drainedMs >= limitMs;
    }
};
