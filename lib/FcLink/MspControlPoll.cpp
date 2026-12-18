#include "MspControlPoll.h"

MspControlPoll::MspControlPoll(MspClient &msp, uint32_t pollPeriodMs, uint16_t armedCommand)
    : msp_(msp), pub_(), pollPeriodMs_(pollPeriodMs), nextPollAt_(0), armedCommand_(armedCommand),
      armedInFlight_(false), armed_()
{
}

void MspControlPoll::redetected()
{
    restart();
    nextPollAt_ = 0;

    armedInFlight_ = false;
    armed_.redetected();
    pub_.redetected();
}

void MspControlPoll::finishPoll(const ControlSample *values, uint32_t now)
{
    ControlSample s;
    if (values != nullptr && qualified())
    {
        s = *values;
        s.valid = true;
    }
    pub_.publish(s);
    nextPollAt_ = now + pollPeriodMs_;
}

void MspControlPoll::sendArmedReading(uint32_t now)
{
    if (msp_.request(armedCommand_, now))
    {
        armedInFlight_ = true;
    }
}

void MspControlPoll::armedReadingEnded(const MspClient::Reply &r, uint32_t now)
{
    armedInFlight_ = false;
    const ArmedReading decoded = (r.outcome == MspClient::Outcome::Answered) ? decodeArmed(r.payload, r.len) : ArmedReading::Unknown;
    armed_.terminated(r.outcome, decoded, now);
}
