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

    if (!intervalOpen_)
    {
        startInterval(now);
    }

    if (o == Observation::Failed)
    {
        deadline_ += pollPeriodMs_;
        return;
    }

    if (o == Observation::GuardAsserted)
    {
        sawAsserted_ = true;
        return;
    }

    if (sawAsserted_)
    {
        qualified_ = true;
        return;
    }

    if (failsafeDelayKnown_ && (int32_t)(now - deadline_) > 0)
    {
        qualified_ = true;
    }
}
