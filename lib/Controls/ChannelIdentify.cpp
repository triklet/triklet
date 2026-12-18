#include "ChannelIdentify.h"

namespace
{

uint16_t medianOfFive(const uint16_t *v)
{
    uint16_t s[5];
    for (int i = 0; i < 5; i++)
        s[i] = v[i];
    for (int i = 1; i < 5; i++)
    {
        const uint16_t key = s[i];
        int j = i - 1;
        while (j >= 0 && s[j] > key)
        {
            s[j + 1] = s[j];
            j--;
        }
        s[j + 1] = key;
    }
    return s[2];
}

uint16_t absDiff(uint16_t a, uint16_t b)
{
    return a > b ? (uint16_t)(a - b) : (uint16_t)(b - a);
}

bool runReached(uint8_t &run, uint8_t target, bool agrees)
{
    if (!agrees)
    {
        run = 0;
        return false;
    }
    if (run < target)
        run++;
    return run >= target;
}

} // namespace

ChannelIdentify::ChannelIdentify(uint32_t leaseMs)
    : state_(State::Idle), rejection_(Rejection::None), aux_(0),
      leaseMs_(leaseMs), startedAt_(0), leaseAt_(0), auxCount_(0), baseline_(),
      window_(), next_(0), filled_(0), movedRun_(), moved_(),
      epoch_(0), haveEpoch_(false)
{
}

void ChannelIdentify::reset()
{
    rejection_ = Rejection::None;
    aux_ = 0;
    auxCount_ = 0;
    next_ = 0;
    filled_ = 0;
    for (uint8_t i = 0; i < kMaxAux; i++)
    {
        baseline_[i] = 0;
        movedRun_[i] = 0;
        moved_[i] = false;
    }
}

void ChannelIdentify::start(uint32_t now)
{
    reset();
    haveEpoch_ = false;
    state_ = State::Baselining;
    startedAt_ = now;
    leaseAt_ = now;
}

void ChannelIdentify::refreshLease(uint32_t now)
{
    leaseAt_ = now;
}

void ChannelIdentify::abandon()
{
    reset();
    state_ = State::Idle;
}

uint16_t ChannelIdentify::baselineFor(uint8_t aux) const
{
    if (aux == 0)
        return 0;
    const uint8_t ch = (uint8_t)(aux - 1);
    return ch < auxCount_ ? baseline_[ch] : 0;
}

uint32_t ChannelIdentify::movedMask() const
{
    uint32_t mask = 0;
    for (uint8_t ch = 0; ch < auxCount_; ch++)
    {
        if (moved_[ch])
            mask |= (uint32_t)1 << ch;
    }
    return mask;
}

void ChannelIdentify::rejectWith(Rejection r)
{
    state_ = State::Rejected;
    rejection_ = r;
    aux_ = 0;
}

void ChannelIdentify::finishBaseline()
{
    for (uint8_t ch = 0; ch < auxCount_; ch++)
    {
        baseline_[ch] = medianOfFive(window_[ch]);
    }
    next_ = 0;
    filled_ = 0;
    state_ = State::Acquiring;
}

void ChannelIdentify::update(const ControlSample &s, uint32_t now)
{
    if (state_ == State::Idle)
    {
        return;
    }

    if (!haveEpoch_)
    {
        epoch_ = s.epoch;
        haveEpoch_ = true;
    }
    else if (s.epoch != epoch_)
    {
        epoch_ = s.epoch;
        if (state_ != State::Rejected)
        {
            reset();
            state_ = State::Baselining;
        }
    }

    if (state_ != State::Rejected)
    {
        characterise(s);
    }

    tick(now);
}

void ChannelIdentify::characterise(const ControlSample &s)
{
    if (!s.valid)
    {
        next_ = 0;
        filled_ = 0;
        for (uint8_t i = 0; i < auxCount_; i++)
            movedRun_[i] = 0;
        return;
    }

    if (s.count <= ControlSample::kFirstAuxIndex)
    {
        return;
    }
    if (auxCount_ == 0)
    {
        const uint8_t available = (uint8_t)(s.count - ControlSample::kFirstAuxIndex);
        auxCount_ = available < kMaxAux ? available : kMaxAux;
    }

    if (state_ == State::Baselining)
    {
        for (uint8_t ch = 0; ch < auxCount_; ch++)
        {
            uint16_t v = 0;
            if (s.aux((uint8_t)(ch + 1), v))
                window_[ch][next_] = v;
        }
        next_ = (uint8_t)((next_ + 1) % kBaselineSamples);
        if (filled_ < kBaselineSamples)
            filled_++;
        if (filled_ >= kBaselineSamples)
        {
            finishBaseline();
        }
        return;
    }

    uint8_t movedCount = 0;
    uint8_t onlyMoved = 0;
    for (uint8_t ch = 0; ch < auxCount_; ch++)
    {
        uint16_t v = 0;
        if (!s.aux((uint8_t)(ch + 1), v))
            continue;
        if (runReached(movedRun_[ch], kMovedSamples, absDiff(v, baseline_[ch]) >= kMovedUs))
        {
            moved_[ch] = true;
        }
        if (moved_[ch])
        {
            movedCount++;
            onlyMoved = ch;
        }
    }

    if (movedCount >= 2)
    {
        rejectWith(Rejection::Ambiguous);
        return;
    }

    if (movedCount == 1 && state_ == State::Acquiring)
    {
        aux_ = (uint8_t)(onlyMoved + 1);
        state_ = State::Identified;
    }
}

void ChannelIdentify::tick(uint32_t now)
{
    if (state_ == State::Idle)
    {
        return;
    }

    if ((int32_t)(now - leaseAt_) > (int32_t)leaseMs_)
    {
        abandon();
        return;
    }

    if ((state_ == State::Acquiring || state_ == State::Baselining) && (int32_t)(now - startedAt_) >= (int32_t)kAcquisitionMs)
    {
        rejectWith(Rejection::NoMovement);
    }
}
