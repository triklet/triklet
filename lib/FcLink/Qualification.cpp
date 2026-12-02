#include "Qualification.h"

namespace
{

inline uint32_t maxOf(uint32_t a, uint32_t b)
{
    return a > b ? a : b;
}

} // namespace

BetaflightQualification::BetaflightQualification(uint32_t pollPeriodMs)
    : pollPeriodMs_(pollPeriodMs), failsafeDelayTenths_(0),
      failsafeDelayKnown_(false), intervalOpen_(false), deadline_(0),
      sawAsserted_(false), qualified_(false)
{
}

void BetaflightQualification::redetected()
{
    intervalOpen_ = false;
    deadline_ = 0;
    sawAsserted_ = false;
    qualified_ = false;
}

void BetaflightQualification::setFailsafeDelay(uint8_t tenths)
{
    failsafeDelayTenths_ = tenths;
    failsafeDelayKnown_ = true;
}

void BetaflightQualification::failsafeDelayUnavailable()
{
    failsafeDelayKnown_ = false;
}

// margin exists to guarantee the assertion is OBSERVED, not merely that it has
// occurred. Both formulae are normative.
uint32_t BetaflightQualification::marginMs() const
{
    return maxOf(2u * pollPeriodMs_, 100u);
}

uint32_t BetaflightQualification::graceMs() const
{
    const uint32_t fromConfig = (uint32_t)failsafeDelayTenths_ * 100u;
    return maxOf(fromConfig, 100u) + marginMs();
}

void BetaflightQualification::startInterval(uint32_t now)
{
    intervalOpen_ = true;
    deadline_ = now + graceMs();
}

void BetaflightQualification::observe(Observation o, uint32_t now)
{
    if (qualified_)
    {
        return;
    }

    // Measured from the bridge's first MSP exchange with this FC, whatever that
    // exchange produced.
    if (!intervalOpen_)
    {
        startInterval(now);
    }

    if (o == Observation::Failed)
    {
        // Continuity is counted in observations. A failed transaction
        // extends the interval by one poll period rather than passing silently,
        // so a link that answers nothing cannot age its way to qualified.
        deadline_ += pollPeriodMs_;
        return;
    }

    if (o == Observation::GuardAsserted)
    {
        sawAsserted_ = true;
        return;
    }

    // Guard clear, with channel data behind it.
    if (sawAsserted_)
    {
        qualified_ = true; // condition A
        return;
    }

    // Condition B, and only when failsafe_delay is known: there is no safe
    // fixed fallback, so an unavailable read means condition A only.
    if (failsafeDelayKnown_ && (int32_t)(now - deadline_) > 0)
    {
        qualified_ = true;
    }
}
