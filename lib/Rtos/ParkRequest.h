#pragma once

#include <atomic>
#include <stdint.h>

class ParkRequest
{
public:
    void ask()
    {
        State s = State::Running;
        (void)state_.compare_exchange_strong(s, State::Wanted, std::memory_order_acq_rel, std::memory_order_acquire);
    }

    bool withdraw()
    {
        State s = State::Wanted;
        return state_.compare_exchange_strong(s, State::Running, std::memory_order_acq_rel, std::memory_order_acquire) ||
               s == State::Running;
    }

    bool park()
    {
        State s = state_.load(std::memory_order_acquire);
        if (s == State::Wanted)
        {
            (void)state_.compare_exchange_strong(s, State::Parked, std::memory_order_acq_rel, std::memory_order_acquire);
        }
        return s != State::Running;
    }

    bool wanted() const { return state_.load(std::memory_order_acquire) != State::Running; }
    bool parked() const { return state_.load(std::memory_order_acquire) == State::Parked; }

private:
    enum class State : uint8_t
    {
        Running,
        Wanted,
        Parked,
    };
    std::atomic<State> state_{State::Running};
};
