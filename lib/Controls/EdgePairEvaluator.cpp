#include "EdgePairEvaluator.h"

EdgePairEvaluator::EdgePairEvaluator()
    : aux_(1), range_(Range{0, 0}), inRange_(), spacing_(), entering_(), leaving_(),
      epoch_(0), haveEpoch_(false)
{
}

void EdgePairEvaluator::configure(const Config &cfg)
{
    aux_ = cfg.aux;
    range_ = RangeEvaluator(cfg.range, cfg.hysteresisUs);
    spacing_ = MinInterval(cfg.minIntervalMs);
    entering_ = enteringEvent(cfg);
    leaving_ = leavingEvent(cfg);

    rebaseline();
}

void EdgePairEvaluator::rebaseline()
{
    haveEpoch_ = false;
}

void EdgePairEvaluator::baseline(const ControlSample &s)
{
    uint16_t v = 0;
    bool inRange = false;

    if (s.aux(aux_, v))
    {
        range_.baseline(v);
        inRange = range_.active();
    }

    inRange_.baseline(inRange);
}

ControlEvent EdgePairEvaluator::applySample(const ControlSample &s, uint32_t now)
{
    uint16_t v = 0;
    if (!s.valid || !s.aux(aux_, v))
    {
        inRange_.update(false, false);
        return ControlEvent();
    }

    if (!inRange_.update(range_.update(v), true))
    {
        return ControlEvent();
    }

    const ControlEvent &ev = inRange_.value() ? entering_ : leaving_;

    if (ev.kind == ControlEventKind::None)
    {
        return ControlEvent();
    }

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
