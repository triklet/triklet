#include "StickGesture.h"

static_assert(2 * StickGesture::kPumps * StickGesture::kDwellMaxMs <= StickGesture::kTotalMs,
              "the dwells no longer bound the gesture inside its total");

namespace
{

enum class Position : uint8_t
{
    Low,
    Centred,
    High,
};

Position decode(uint16_t us)
{
    if (us < StickGesture::kLowBelowUs)
    {
        return Position::Low;
    }
    return us > StickGesture::kHighAboveUs ? Position::High : Position::Centred;
}

} // namespace

void StickGesture::sample(const ControlSample &s, uint32_t now)
{
    tick(now);

    // Loss of current RC data, and a new qualification, each start it again.
    if (!s.valid || s.count <= kThrottle)
    {
        reset();
        return;
    }
    if (s.epoch != epoch_)
    {
        reset();
        epoch_ = s.epoch;
    }

    // The gesture visits two positions, rest and pitch low.
    const Position pitch = decode(s.values[kPitch]);
    if (decode(s.values[kThrottle]) != Position::Low || decode(s.values[kRoll]) != Position::Centred ||
        decode(s.values[kYaw]) != Position::Centred || pitch == Position::High)
    {
        reset();
        return;
    }

    const uint32_t dwell = now - since_;
    switch (step_)
    {
    case Step::Idle:
        break;

    case Step::Ready:
        if (pitch == Position::Low)
        {
            step_ = Step::Low;
            since_ = now;
        }
        return;

    case Step::Low:
        if (pitch == Position::Low)
        {
            return;
        }
        if (dwell < kDwellMinMs)
        {
            reset();
            break;
        }
        pumps_++;
        step_ = Step::Centred;
        since_ = now;
        return;

    case Step::Centred:
        if (pitch == Position::Centred)
        {
            if (pumps_ < kPumps || dwell < kDwellMinMs)
            {
                return;
            }
            recognised_ = true;
            reset();
            break;
        }
        // Pulled again: the last pump has no next pull, and a short centred
        // dwell is no pump.
        if (pumps_ == kPumps || dwell < kDwellMinMs)
        {
            reset();
            return;
        }
        step_ = Step::Low;
        since_ = now;
        return;
    }

    if (pitch == Position::Centred)
    {
        step_ = Step::Ready;
    }
}

void StickGesture::tick(uint32_t now)
{
    if (inProgress() && now - since_ > kDwellMaxMs)
    {
        reset();
    }
}

void StickGesture::abandon()
{
    reset();
    recognised_ = false;
}

bool StickGesture::takeRecognised()
{
    const bool r = recognised_;
    recognised_ = false;
    return r;
}

void StickGesture::reset()
{
    step_ = Step::Idle;
    pumps_ = 0;
}
