#pragma once

#include <stdint.h>

#include "MspClient.h"
#include "MspControlPoll.h"
#include "Qualification.h"

class BetaflightControlPoll : public MspControlPoll
{
public:
    static const uint8_t kFailsafeConfigAttempts = 3;
    static const uint8_t kBoxIdsAttempts = 3;

    BetaflightControlPoll(MspClient &msp, uint32_t pollPeriodMs);

    bool qualified() const override { return qual_.qualified(); }

    bool atBoundary() const override { return step_ == Step::Status; }
    void issue(uint32_t now) override;
    void ended(const MspClient::Reply &r, uint32_t now) override;

    bool armBitKnown() const { return armBitKnown_; }
    uint8_t armBit() const { return armBit_; }

private:
    enum class Step : uint8_t
    {
        BoxIds,
        Failsafe,
        Status,
        Rc,
    };

    void restart() override;
    ArmedReading decodeArmed(const uint8_t *payload, uint8_t len) const override;
    void endPoll(Observation o, uint32_t now, const ControlSample *rc = nullptr);

    BetaflightQualification qual_;

    Step step_;
    uint8_t boxIdsTries_;
    uint8_t failsafeTries_;

    bool armBitKnown_;
    uint8_t armBit_;
};
