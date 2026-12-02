#pragma once

#include <stdint.h>

#include "MspClient.h"
#include "MspControlPoll.h"
#include "Qualification.h"

// Poll, one transaction at a time:
//     MSP_STATUS -> RX-invalid guard: asserted freezes, no channel data is read
//     MSP_RC     -> the sample
// A configured failsafe substitution is taken as pilot intent.
//
// Outside the poll: MSP_BOXIDS once per detection to locate the ARM bit, and
// MSP_STATUS once per Setup request to read it.

class BetaflightControlPoll : public MspControlPoll
{
public:
    // Tries before failsafe_delay is declared unavailable rather than stall
    // qualification. Without MSP_BOXIDS the arming reading is Unknown; camera
    // control does not wait for it.
    static const uint8_t kFailsafeConfigAttempts = 3;
    static const uint8_t kBoxIdsAttempts = 3;

    BetaflightControlPoll(MspClient &msp, uint32_t pollPeriodMs);

    bool qualified() const override { return qual_.qualified(); }

    bool atBoundary() const override { return step_ == Step::Status; }
    void issue(uint32_t now) override;
    void ended(const MspClient::Reply &r, uint32_t now) override;

    // False until MSP_BOXIDS lists permanent ID 0.
    bool armBitKnown() const { return armBitKnown_; }
    uint8_t armBit() const { return armBit_; }

private:
    enum class Step : uint8_t
    {
        BoxIds,   // once per detection, ahead of polling
        Failsafe, // failsafe_delay read, once per detection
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
