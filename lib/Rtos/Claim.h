#pragma once

#include <atomic>

template <typename State, State Free>
class Claim
{
public:
    bool take(State want)
    {
        State free = Free;
        return holder_.compare_exchange_strong(free, want);
    }

    void give(State held) { (void)holder_.compare_exchange_strong(held, Free); }

    State holder() const { return holder_.load(); }

private:
    std::atomic<State> holder_{Free};
};
