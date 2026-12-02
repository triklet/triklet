#pragma once

#include <stdint.h>

// The range rules: hysteresis, minimum width and latch initialisation. The
// stored range is the user's; hysteresis exists only here.

struct Range
{
    uint16_t min;
    uint16_t max;
};

class RangeEvaluator
{
public:
    static const uint16_t kDefaultHysteresisUs = 10;

    // Values beyond the axis are decided at the limit; displays still show
    // the FC's number.
    static const uint16_t kAxisMinUs = 900;
    static const uint16_t kAxisMaxUs = 2100;

    static uint16_t evaluatedAt(uint16_t value)
    {
        if (value < kAxisMinUs)
            return kAxisMinUs;
        if (value > kAxisMaxUs)
            return kAxisMaxUs;
        return value;
    }

    explicit RangeEvaluator(Range range, uint16_t hysteresisUs = kDefaultHysteresisUs)
        : range_(range), hysteresis_(hysteresisUs), active_(false) {}

    // Checked by setup, not by the evaluator.
    static bool widthIsAcceptable(Range r, uint16_t hysteresisUs = kDefaultHysteresisUs)
    {
        return r.max > r.min && (uint32_t)(r.max - r.min) >= 4u * hysteresisUs;
    }

    static bool separationIsAcceptable(Range a, Range b,
                                       uint16_t hysteresisUs = kDefaultHysteresisUs);

    // Every width and every pair.
    static bool setIsAcceptable(const Range *r, uint8_t n,
                                uint16_t hysteresisUs = kDefaultHysteresisUs);

    // Thresholds of an open side (an edge on an axis limit), never tripped.
    static const uint32_t kOpenBelow = 0u;
    static const uint32_t kOpen = 0xFFFFFFFFu;

    // Enter while enterFrom <= v <= enterTo, leave when v < leaveUnder or
    // v > leaveOver.
    struct Thresholds
    {
        uint32_t enterFrom;
        uint32_t enterTo;
        uint32_t leaveUnder;
        uint32_t leaveOver;

        // No real threshold collides with either sentinel (the least is 891).
        static bool isOpen(uint32_t t) { return t == kOpenBelow || t == kOpen; }
    };

    // The only construction of the thresholds: update(), the reachability
    // checks and the Setup monitor all use it.
    static Thresholds thresholdsOf(Range r, uint16_t hysteresisUs = kDefaultHysteresisUs);

    Thresholds thresholds() const { return thresholdsOf(range_, hysteresis_); }

    // Can any value on the clamped axis enter, or leave, this range?
    static bool canEnter(Range r, uint16_t hysteresisUs = kDefaultHysteresisUs);
    static bool canLeave(Range r, uint16_t hysteresisUs = kDefaultHysteresisUs);

    // Sets the latch from the nominal range, without hysteresis.
    void baseline(uint16_t value)
    {
        const uint16_t v = evaluatedAt(value);
        active_ = (v >= range_.min && v <= range_.max);
    }

    // Enter at min+h / max-h, leave at min-h / max+h; a side on the axis limit
    // is open.
    bool update(uint16_t value);

    bool active() const { return active_; }
    Range range() const { return range_; }
    uint16_t hysteresis() const { return hysteresis_; }

private:
    Range range_;
    uint16_t hysteresis_;
    bool active_;
};
