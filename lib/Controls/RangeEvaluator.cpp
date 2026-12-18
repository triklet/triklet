#include "RangeEvaluator.h"

namespace
{
inline bool onFloor(uint16_t edge)
{
    return edge <= RangeEvaluator::kAxisMinUs;
}
inline bool onCeiling(uint16_t edge)
{
    return edge >= RangeEvaluator::kAxisMaxUs;
}

inline uint32_t minus(uint16_t edge, uint16_t h)
{
    return edge > h ? (uint32_t)(edge - h) : 0u;
}

inline uint32_t enterFrom(uint16_t min, uint16_t h)
{
    return onFloor(min) ? RangeEvaluator::kOpenBelow : (uint32_t)min + h;
}

inline uint32_t enterTo(uint16_t max, uint16_t h)
{
    return onCeiling(max) ? RangeEvaluator::kOpen : minus(max, h);
}

inline uint32_t leaveUnder(uint16_t min, uint16_t h)
{
    return onFloor(min) ? RangeEvaluator::kOpenBelow : minus(min, h);
}

inline uint32_t leaveOver(uint16_t max, uint16_t h)
{
    return onCeiling(max) ? RangeEvaluator::kOpen : (uint32_t)max + h;
}

} // namespace

bool RangeEvaluator::separationIsAcceptable(Range a, Range b, uint16_t hysteresisUs)
{
    const uint16_t bounds[4] = {a.min, a.max, b.min, b.max};
    const uint32_t minGap = 2u * hysteresisUs;

    for (uint8_t i = 0; i < 2; i++)
    {
        for (uint8_t j = 2; j < 4; j++)
        {
            const uint32_t hi = bounds[i] > bounds[j] ? bounds[i] : bounds[j];
            const uint32_t lo = bounds[i] > bounds[j] ? bounds[j] : bounds[i];
            if (hi - lo < minGap)
            {
                return false;
            }
        }
    }
    return true;
}

bool RangeEvaluator::setIsAcceptable(const Range *r, uint8_t n, uint16_t hysteresisUs)
{
    for (uint8_t i = 0; i < n; i++)
    {
        if (!widthIsAcceptable(r[i], hysteresisUs))
            return false;
        for (uint8_t j = (uint8_t)(i + 1); j < n; j++)
        {
            if (!separationIsAcceptable(r[i], r[j], hysteresisUs))
                return false;
        }
    }
    return true;
}

RangeEvaluator::Thresholds RangeEvaluator::thresholdsOf(Range r, uint16_t hysteresisUs)
{
    Thresholds t;
    t.enterFrom = enterFrom(r.min, hysteresisUs);
    t.enterTo = enterTo(r.max, hysteresisUs);
    t.leaveUnder = leaveUnder(r.min, hysteresisUs);
    t.leaveOver = leaveOver(r.max, hysteresisUs);
    return t;
}

bool RangeEvaluator::canEnter(Range r, uint16_t hysteresisUs)
{
    const Thresholds t = thresholdsOf(r, hysteresisUs);
    const uint32_t lo = t.enterFrom > kAxisMinUs ? t.enterFrom : (uint32_t)kAxisMinUs;
    const uint32_t hi = t.enterTo < kAxisMaxUs ? t.enterTo : (uint32_t)kAxisMaxUs;
    return lo <= hi;
}

bool RangeEvaluator::canLeave(Range r, uint16_t hysteresisUs)
{
    const Thresholds t = thresholdsOf(r, hysteresisUs);
    return t.leaveUnder > kAxisMinUs || t.leaveOver < kAxisMaxUs;
}

bool RangeEvaluator::update(uint16_t value)
{
    const uint32_t v = evaluatedAt(value);
    const Thresholds t = thresholds();

    if (active_)
    {
        if (v < t.leaveUnder || v > t.leaveOver)
        {
            active_ = false;
        }
    }
    else
    {
        if (v >= t.enterFrom && v <= t.enterTo)
        {
            active_ = true;
        }
    }
    return active_;
}
