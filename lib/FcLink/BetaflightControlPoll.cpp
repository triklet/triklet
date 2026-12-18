#include "BetaflightControlPoll.h"

#include "MspPayloads.h"
#include "msp_ids.h"

BetaflightControlPoll::BetaflightControlPoll(MspClient &msp, uint32_t pollPeriodMs)
    : MspControlPoll(msp, pollPeriodMs, MSP_STATUS), qual_(pollPeriodMs), step_(Step::BoxIds),
      boxIdsTries_(0), failsafeTries_(0), armBitKnown_(false), armBit_(0)
{
}

void BetaflightControlPoll::restart()
{
    qual_.redetected();
    step_ = Step::BoxIds;
    boxIdsTries_ = 0;
    failsafeTries_ = 0;

    armBitKnown_ = false;
}

void BetaflightControlPoll::issue(uint32_t now)
{
    switch (step_)
    {
    case Step::BoxIds:
        msp_.request(MSP_BOXIDS, now);
        return;

    case Step::Failsafe:
        msp_.request(MSP_FAILSAFE_CONFIG, now);
        return;

    case Step::Status:
        if (!pollDue(now))
        {
            return;
        }
        msp_.request(MSP_STATUS, now);
        return;

    case Step::Rc:
        msp_.request(MSP_RC, now);
        return;
    }
}

void BetaflightControlPoll::ended(const MspClient::Reply &r, uint32_t now)
{
    const bool answered = (r.outcome == MspClient::Outcome::Answered);

    switch (step_)
    {
    case Step::BoxIds: {
        uint8_t bit = 0;
        if (answered && mspDecodeBoxIdsArmBit(r.payload, r.len, bit))
        {
            armBitKnown_ = true;
            armBit_ = bit;
        }
        else if (answered)
        {
            armBitKnown_ = false;
        }
        else if (++boxIdsTries_ < kBoxIdsAttempts)
        {
            return;
        }
        step_ = Step::Failsafe;
        return;
    }

    case Step::Failsafe: {
        uint8_t tenths = 0;
        if (answered && mspDecodeFailsafeDelay(r.payload, r.len, tenths))
        {
            qual_.setFailsafeDelay(tenths);
        }
        else if (++failsafeTries_ < kFailsafeConfigAttempts)
        {
            return;
        }
        else
        {
            qual_.failsafeDelayUnavailable();
        }
        step_ = Step::Status;
        return;
    }

    case Step::Status: {
        BfStatus s;
        if (!answered || !mspDecodeBfStatus(r.payload, r.len, s))
        {
            endPoll(Observation::Failed, now);
            return;
        }
        if (s.rxFailsafeAsserted())
        {
            endPoll(Observation::GuardAsserted, now);
            return;
        }
        step_ = Step::Rc;
        return;
    }

    case Step::Rc: {
        ControlSample rc;
        if (!answered || !mspDecodeRc(r.payload, r.len, rc.values,
                                      ControlSample::kMaxChannels, rc.count))
        {
            endPoll(Observation::Failed, now);
            return;
        }

        endPoll(Observation::GuardClear, now, &rc);
        return;
    }
    }
}

ArmedReading BetaflightControlPoll::decodeArmed(const uint8_t *payload, uint8_t len) const
{
    BfStatus s;
    bool set = false;
    if (mspDecodeBfStatus(payload, len, s) && armBitKnown_ && s.flightMode(armBit_, set))
    {
        return set ? ArmedReading::Armed : ArmedReading::Disarmed;
    }
    return ArmedReading::Unknown;
}

void BetaflightControlPoll::endPoll(Observation o, uint32_t now, const ControlSample *rc)
{
    qual_.observe(o, now);

    finishPoll(o == Observation::GuardClear ? rc : nullptr, now);
    step_ = Step::Status;
}
