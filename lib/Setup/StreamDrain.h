#pragma once

#include <stddef.h>
#include <stdint.h>

constexpr uint32_t kSseAckTimeoutMs = 15000;

constexpr uint32_t kPageStaleMs = 3000;

constexpr uint32_t kSupersededAckMs = 2000;
static_assert(kSupersededAckMs < kPageStaleMs, "the page it left is told before it would poll");

constexpr char kSuperseded[] = "event: superseded\ndata: \n\n";
constexpr char kClosedNotice[] = "event: closed\ndata: Stopped\n\n";

inline size_t streamToEvict(const uint32_t *opened, const bool *done, size_t count, size_t newest)
{
    size_t first = count;
    for (size_t i = 0; i < count; i++)
    {
        if (i == newest)
        {
            continue;
        }
        if (first == count || (done[i] != done[first] ? done[i] : opened[i] < opened[first]))
        {
            first = i;
        }
    }
    return first;
}

struct StreamDrain
{
    uint32_t drainedMs;
    uint32_t limitMs;

    void open(uint32_t now) { watch(now, kSseAckTimeoutMs); }

    void supersede(uint32_t now) { watch(now, kSupersededAckMs); }

    bool poll(uint32_t now, size_t waiting)
    {
        if (waiting == 0)
        {
            drainedMs = now;
            return false;
        }
        return now - drainedMs >= limitMs;
    }

    void watch(uint32_t now, uint32_t limit)
    {
        drainedMs = now;
        limitMs = limit;
    }

    bool progress(uint32_t now, size_t acked, size_t waiting)
    {
        return poll(now, acked != 0 ? 0 : waiting);
    }
};
