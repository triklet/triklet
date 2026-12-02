#pragma once

#include <stdint.h>

#include "ArmedReadingRequest.h"
#include "FcSources.h"
#include "MspClient.h"
#include "SamplePublisher.h"

// The control input and the armed reading read from the FC over MSP, for a
// product with no other source of either. FcExchange decides when each
// transaction goes: the poll's own, and the armed reading at a poll boundary.
class MspControlPoll : public ControlInput, public ArmedAuthority
{
public:
    bool takeSample(ControlSample &out) override { return pub_.take(out); }

    // Its own MSP transaction at the next poll boundary, never a reused status
    // read. Retried only while the FC is silent and an attempt can still start
    // before deadline.
    void requestArmedReading(uint32_t deadline) override { armed_.request(deadline, armedInFlight_); }
    void retireArmedReading() override { armed_.retire(armedInFlight_); }
    bool takeArmedReading(ArmedReading &out) override { return armed_.take(out); }

    // An FC that restarted is re-qualified from nothing, and a pending armed
    // reading resolves Unknown.
    void redetected();

    bool armedReadingOwed() const { return armed_.open(); }
    void expireArmedReading(uint32_t now) { armed_.expire(now); }
    void sendArmedReading(uint32_t now);
    void armedReadingEnded(const MspClient::Reply &r, uint32_t now);

    // Between polls, where a reading or an OSD write may go first.
    virtual bool atBoundary() const = 0;

    // The poll's next transaction; at a boundary, only once the period is up.
    virtual void issue(uint32_t now) = 0;
    virtual void ended(const MspClient::Reply &r, uint32_t now) = 0;

protected:
    MspControlPoll(MspClient &msp, uint32_t pollPeriodMs, uint16_t armedCommand);

    virtual void restart() = 0;

    // Pacing is between polls: a poll starts once the period since the last
    // one finished is up.
    bool pollDue(uint32_t now) const { return (int32_t)(now - nextPollAt_) >= 0; }

    // Ends a poll. Its values are published valid only while qualified; null
    // publishes the poll as having produced none.
    void finishPoll(const ControlSample *values, uint32_t now);

    // Called only for an answer. Unknown unless positive.
    virtual ArmedReading decodeArmed(const uint8_t *payload, uint8_t len) const = 0;

    MspClient &msp_;
    SamplePublisher pub_;

private:
    const uint32_t pollPeriodMs_;
    uint32_t nextPollAt_;
    const uint16_t armedCommand_;
    bool armedInFlight_;
    ArmedReadingRequest armed_;
};
