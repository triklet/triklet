#pragma once

#include <atomic>

// The one busy flag: a word two tasks claim with a compare-and-set, because
// neither can wait on the other. Only the holder gives it back.
template <typename State, State Free>
class Claim
{
public:
    // True when the claim was free and is now `want`'s.
    bool take(State want)
    {
        State free = Free;
        return holder_.compare_exchange_strong(free, want);
    }

    // Frees the claim when `held` holds it, and does nothing when it does not.
    void give(State held) { (void)holder_.compare_exchange_strong(held, Free); }

    State holder() const { return holder_.load(); }

private:
    std::atomic<State> holder_{Free};
};
