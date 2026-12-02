#include "EdgePairEvaluator.h"

EdgePairEvaluator::EdgePairEvaluator()
    : aux_(1), range_(Range{0, 0}), enter_(PushButton::kNoSpacing),
      leave_(PushButton::kNoSpacing), spacing_(), entering_(), leaving_(),
      epoch_(0), haveEpoch_(false)
{
    // Does not call configure(): the event hooks are pure here. A derived kind
    // configures from its own constructor body, where its vtable is in place.
}

void EdgePairEvaluator::configure(const Config &cfg)
{
    aux_ = cfg.aux;
    range_ = RangeEvaluator(cfg.range, cfg.hysteresisUs);
    enter_ = PushButton(PushButton::kNoSpacing);
    leave_ = PushButton(PushButton::kNoSpacing);
    spacing_ = MinInterval(cfg.minIntervalMs);
    entering_ = enteringEvent(cfg);
    leaving_ = leavingEvent(cfg);

    rebaseline();
}

void EdgePairEvaluator::rebaseline()
{
    // Forgetting the epoch routes the next sample through baseline(), the same
    // path as startup, RX-loss recovery and an FC reboot. epoch_ is
    // left as is: update() tests haveEpoch_ first.
    haveEpoch_ = false;
}

// The baseline never generates a press: one rule for both edges.
void EdgePairEvaluator::baseline(const ControlSample &s)
{
    uint16_t v = 0;
    bool inRange = false;

    // The latch comes from the nominal edge, with no hysteresis, so a
    // first sample inside the band has a defined result.
    if (s.aux(aux_, v))
    {
        range_.baseline(v);
        inRange = range_.active();
    }

    // Each button is baselined on the side it watches: the crossing the current
    // position would have emitted is consumed, the other stays armed.
    enter_.baseline(inRange);
    leave_.baseline(!inRange);
}

ControlEvent EdgePairEvaluator::applySample(const ControlSample &s, uint32_t now)
{
    // While the sample is invalid the last accepted state is frozen.
    // An edge while frozen is lost. A frame too short for the channel
    // moves nothing either; both runs are broken.
    uint16_t v = 0;
    if (!s.valid || !s.aux(aux_, v))
    {
        enter_.update(false, false, now);
        leave_.update(false, false, now);
        return ControlEvent();
    }

    const bool inRange = range_.update(v);

    // Both are updated on every sample: a button handed false is what re-arms
    // it, so returning early would leave the opposite edge stale. At most one
    // can be true, being handed opposite sides of one latch.
    const bool entered = enter_.update(inRange, true, now);
    const bool left = leave_.update(!inRange, true, now);

    if (!entered && !left)
    {
        return ControlEvent();
    }

    const ControlEvent &ev = entered ? entering_ : leaving_;

    // An unnamed crossing (the Trigger's leave) must not spend the window: the
    // interval spaces commands, and a release after a press would otherwise
    // suppress the next press for 400 ms. Tested before the window; the
    // crossing is already consumed above.
    if (ev.kind == ControlEventKind::None)
    {
        return ControlEvent();
    }

    // One window for the control. Both buttons have already
    // consumed the qualified crossing, so a refusal discards it; nothing
    // arrives late.
    if (!spacing_.admit(now))
    {
        return ControlEvent();
    }

    return ev;
}

ControlEvent EdgePairEvaluator::update(const ControlSample &s, uint32_t now)
{
    if (!haveEpoch_ || s.epoch != epoch_)
    {
        // The first qualified sample establishes the baseline; an
        // unqualified one adopts nothing, not even the epoch.
        if (!s.valid)
        {
            return ControlEvent();
        }
        baseline(s);
        epoch_ = s.epoch;
        haveEpoch_ = true;
        return ControlEvent();
    }

    return applySample(s, now);
}
