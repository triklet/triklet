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

    // The pilot may have changed modes between boots, so the position is
    // looked up again from nothing.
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
        // Pacing is between polls, never inside one, so the channels are read
        // straight behind the status that let them be read.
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
            // The FC answered and ARM is not an active box: asking again would
            // get the same list. The interlock has no input.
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
        // The delay must be known before the first observation opens the
        // condition-B interval, because that is when the grace is computed.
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
            // The RX-invalid freeze needs no channel data, so none is read.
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
            // No channel data, so this poll is not a clear-guard observation.
            // Counting it as failed only ever delays qualifying.
            endPoll(Observation::Failed, now);
            return;
        }

        // The guard is not read again. The data leads the flag, so
        // these channels may already carry a failsafe substitution; that is
        // the pilot's configured value, and it is acted on.
        endPoll(Observation::GuardClear, now, &rc);
        return;
    }
    }
}

ArmedReading BetaflightControlPoll::decodeArmed(const uint8_t *payload, uint8_t len) const
{
    // A reply with no ARM position to read is UNKNOWN.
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
    // Observed before qualified() is read, so the snapshot that qualifies is
    // itself the one that establishes the baseline.
    qual_.observe(o, now);

    // Values travel only on a poll whose status read clear. Reading that from
    // the observation leaves the two unable to disagree.
    finishPoll(o == Observation::GuardClear ? rc : nullptr, now);
    step_ = Step::Status;
}
