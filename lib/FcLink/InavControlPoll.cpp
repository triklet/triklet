#include "InavControlPoll.h"

#include "MspPayloads.h"
#include "msp_ids.h"

InavControlPoll::InavControlPoll(MspClient &msp, uint32_t pollPeriodMs)
    : MspControlPoll(msp, pollPeriodMs, MSP2_INAV_STATUS), qual_(), step_(Step::Status),
      atPollHead_(true)
{
}

void InavControlPoll::restart()
{
    qual_.redetected();
    step_ = Step::Status;
    atPollHead_ = true;
}

void InavControlPoll::issue(uint32_t now)
{
    if (!pollDue(now))
    {
        return;
    }
    if (msp_.request(step_ == Step::Status ? MSP2_INAV_STATUS : MSP_RC, now))
    {
        atPollHead_ = false;
    }
}

void InavControlPoll::ended(const MspClient::Reply &r, uint32_t now)
{
    const bool answered = (r.outcome == MspClient::Outcome::Answered);

    if (step_ == Step::Status)
    {
        InavStatus s;
        if (!answered || !mspDecodeInavStatus(r.payload, r.len, s))
        {
            endPoll(nullptr, now);
            return;
        }

        qual_.observe(s.armed(), s.rcLinkDisabled());
        step_ = Step::Rc;
        return;
    }

    ControlSample values;
    if (!answered || !mspDecodeRc(r.payload, r.len, values.values,
                                  ControlSample::kMaxChannels, values.count))
    {
        endPoll(nullptr, now);
        return;
    }
    endPoll(&values, now);
}

ArmedReading InavControlPoll::decodeArmed(const uint8_t *payload, uint8_t len) const
{
    InavStatus s;
    if (mspDecodeInavStatus(payload, len, s))
    {
        return s.armed() ? ArmedReading::Armed : ArmedReading::Disarmed;
    }
    return ArmedReading::Unknown;
}

void InavControlPoll::endPoll(const ControlSample *values, uint32_t now)
{
    finishPoll(values, now);
    step_ = qual_.qualified() ? Step::Rc : Step::Status;
    atPollHead_ = true;
}
