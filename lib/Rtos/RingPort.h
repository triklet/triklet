#pragma once

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <stddef.h>
#include <stdint.h>

// Queue.h's Port on the host: a ring under a lock, so a native suite can put a
// producer and a consumer on two threads. A tick is a millisecond here.
template <typename Record, size_t Depth>
class RingPort
{
public:
    void begin()
    {
        std::lock_guard<std::mutex> lock(m_);
        head_ = count_ = 0;
    }

    bool send(const Record &r)
    {
        {
            std::lock_guard<std::mutex> lock(m_);
            if (count_ == Depth)
            {
                return false;
            }
            slots_[(head_ + count_) % Depth] = r;
            count_++;
        }
        cv_.notify_one();
        return true;
    }

    bool receive(Record &out, uint32_t waitTicks)
    {
        std::unique_lock<std::mutex> lock(m_);
        if (!cv_.wait_for(lock, std::chrono::milliseconds(waitTicks), [this] { return count_ > 0; }))
        {
            return false;
        }
        out = slots_[head_];
        head_ = (head_ + 1) % Depth;
        count_--;
        return true;
    }

    void overwrite(const Record &r)
    {
        static_assert(Depth == 1, "only a queue of one is overwritten");
        std::lock_guard<std::mutex> lock(m_);
        head_ = 0;
        slots_[0] = r;
        count_ = 1;
    }

    bool peek(Record &out) const
    {
        std::lock_guard<std::mutex> lock(m_);
        if (count_ > 0)
        {
            out = slots_[head_];
        }
        return count_ > 0;
    }

    bool waiting() const
    {
        std::lock_guard<std::mutex> lock(m_);
        return count_ > 0;
    }

private:
    mutable std::mutex m_;
    std::condition_variable cv_;
    Record slots_[Depth];
    size_t head_ = 0;
    size_t count_ = 0;
};
