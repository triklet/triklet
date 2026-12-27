#pragma once

#include <atomic>
#include <stddef.h>
#include <stdint.h>
#include <type_traits>

template <typename Record, size_t Depth, template <typename, size_t> class Port>
class Queue
{
    static_assert(std::is_trivially_copyable<Record>::value, "a record crosses tasks by copy");
    static_assert(Depth > 0, "a queue holds at least one record");

public:
    void begin() { port_.begin(); }

    bool send(const Record &r)
    {
        if (port_.send(r))
        {
            return true;
        }
        dropped_.fetch_add(1, std::memory_order_relaxed);
        return false;
    }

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

    void discard()
    {
        Record r;
        while (receive(r, 0))
        {
        }
    }

    uint32_t dropped() const { return dropped_.load(std::memory_order_relaxed); }

private:
    Port<Record, Depth> port_;
    std::atomic<uint32_t> dropped_{0};
};

template <typename Record, template <typename, size_t> class Port>
class Snapshot
{
    static_assert(std::is_trivially_copyable<Record>::value, "a record crosses tasks by copy");

public:
    void begin() { port_.begin(); }
    void publish(const Record &r) { port_.overwrite(r); }
    bool read(Record &out) const { return port_.peek(out); }

    Record latest(Record before) const
    {
        (void)read(before);
        return before;
    }

private:
    Port<Record, 1> port_;
};
