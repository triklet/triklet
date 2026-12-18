#pragma once

#include <stdint.h>

#include "MspClient.h"
#include "MspControlPoll.h"
#include "Qualification.h"

class InavControlPoll : public MspControlPoll
{
public:
    InavControlPoll(MspClient &msp, uint32_t pollPeriodMs);

    bool qualified() const override { return qual_.qualified(); }

    bool atBoundary() const override { return atPollHead_; }
    void issue(uint32_t now) override;
    void ended(const MspClient::Reply &r, uint32_t now) override;

private:
    enum class Step : uint8_t
    {
        Status,
        Rc,
    };

    void restart() override;
    ArmedReading decodeArmed(const uint8_t *payload, uint8_t len) const override;
    void endPoll(const ControlSample *values, uint32_t now);

    InavQualification qual_;

    Step step_;
    bool atPollHead_;
};
