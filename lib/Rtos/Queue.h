#pragma once

#include <atomic>
#include <stddef.h>
#include <stdint.h>
#include <type_traits>

// The one mechanism that moves data between tasks; Port is bound per build in
// RtosQueue.h.
template <typename Record, size_t Depth, template <typename, size_t> class Port>
class Queue
{
    static_assert(std::is_trivially_copyable<Record>::value, "a record crosses tasks by copy");
    static_assert(Depth > 0, "a queue holds at least one record");

public:
    void begin() { port_.begin(); }

    // Never blocks; a full queue drops the record and counts it.
    bool send(const Record &r)
    {
        if (port_.send(r))
        {
            return true;
        }
        dropped_.fetch_add(1, std::memory_order_relaxed);
        return false;
    }

    // Never blocks; one producer only. A full queue drops its oldest record and counts it.
    void sendNewest(const Record &r)
    {
        if (port_.send(r))
        {
            return;
        }
        Record oldest;
        (void)port_.receive(oldest, 0);
        dropped_.fetch_add(1, std::memory_order_relaxed);
        (void)port_.send(r);
    }

    bool receive(Record &out, uint32_t waitTicks)
    {
        return (waitTicks != 0 || port_.waiting()) && port_.receive(out, waitTicks);
    }

    uint32_t dropped() const { return dropped_.load(std::memory_order_relaxed); }

private:
    Port<Record, Depth> port_;
    std::atomic<uint32_t> dropped_{0};
};

// The snapshot, a cell: one record, overwritten; a read does not take it.
template <typename Record, template <typename, size_t> class Port>
class Snapshot
{
    static_assert(std::is_trivially_copyable<Record>::value, "a record crosses tasks by copy");

public:
    void begin() { port_.begin(); }
    void publish(const Record &r) { port_.overwrite(r); }
    bool read(Record &out) const { return port_.peek(out); }

    // The last published, or `before` while nothing has been.
    Record latest(Record before) const
    {
        (void)read(before);
        return before;
    }

private:
    Port<Record, 1> port_;
};
