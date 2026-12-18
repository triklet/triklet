#pragma once

#include <stdint.h>

#include "ArmedReadingRequest.h"
#include "FcSources.h"
#include "MspClient.h"
#include "SamplePublisher.h"

class MspControlPoll : public ControlInput, public ArmedAuthority
{
public:
    bool takeSample(ControlSample &out) override { return pub_.take(out); }

    void requestArmedReading(uint32_t deadline) override { armed_.request(deadline, armedInFlight_); }
    void retireArmedReading() override { armed_.retire(armedInFlight_); }
    bool takeArmedReading(ArmedReading &out) override { return armed_.take(out); }

    void redetected();

    bool armedReadingOwed() const { return armed_.open(); }
    void expireArmedReading(uint32_t now) { armed_.expire(now); }
    void sendArmedReading(uint32_t now);
    void armedReadingEnded(const MspClient::Reply &r, uint32_t now);

    virtual bool atBoundary() const = 0;

    virtual void issue(uint32_t now) = 0;
    virtual void ended(const MspClient::Reply &r, uint32_t now) = 0;

protected:
    MspControlPoll(MspClient &msp, uint32_t pollPeriodMs, uint16_t armedCommand);

    virtual void restart() = 0;

    bool pollDue(uint32_t now) const { return (int32_t)(now - nextPollAt_) >= 0; }

    void finishPoll(const ControlSample *values, uint32_t now);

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
