#pragma once

#include <stdint.h>

#include "MspClient.h"
#include "MspControlPoll.h"
#include "Qualification.h"

// INAV freezes values rather than substituting them, so there is no runtime
// validity gate: MSP2_INAV_STATUS qualifies the input once, then MSP_RC alone.
// The arming reading is a separate MSP2_INAV_STATUS and does not feed
// qualification.

class InavControlPoll : public MspControlPoll
{
public:
    InavControlPoll(MspClient &msp, uint32_t pollPeriodMs);

    bool qualified() const override { return qual_.qualified(); }

    // A poll's head, wherever that is: unqualified it begins at the status
    // read, qualified it begins at MSP_RC.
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
