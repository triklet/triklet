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
    // One check, because a poll is paced at its head wherever that head is.
    // Mid-poll the deadline is already behind, so the same test lets it through.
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
            // Nothing can qualify without it, and the baseline must come
            // from the MSP_RC sample concurrent with the reading that
            // qualified.
            endPoll(nullptr, now);
            return;
        }

        // Once qualified the assignment is monotonic, so a later armed
        // reading cannot withdraw it. Only redetection clears it, and polling
        // stops there too, so ARMED not being read again for control once
        // qualified is structural.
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
    // Bit 2 of the U32 at offset 9, and only from a reply long enough to carry
    // the whole word. Not fed to qualification.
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
