#pragma once

#include <stdint.h>

// Startup qualification, Betaflight and INAV, with no MSP. Control input starts
// unqualified and no camera control happens until it qualifies.

// Continuity is counted in observations, not wall time; a failure extends the
// interval.
enum class Observation : uint8_t
{
    Failed,        // unanswered or failed status transaction
    GuardAsserted, // status read, ARMING_DISABLED_RX_FAILSAFE set
    GuardClear,    // status read clear, and the channels behind it
};

// 10 Hz, the MSP_RC poll rate of both control polls and its floor.
static const uint32_t kFcPollPeriodMs = 100;

// Qualifies when the guard is seen asserted then clear, or stays clear past the
// grace.
class BetaflightQualification
{
public:
    explicit BetaflightQualification(uint32_t pollPeriodMs = kFcPollPeriodMs);

    // The grace clock restarts on any FC re-detection.
    void redetected();

    // Tenths of a second, with the FC's 100 ms floor. Unavailable: only the
    // asserted-then-clear path can qualify.
    void setFailsafeDelay(uint8_t tenths);
    void failsafeDelayUnavailable();

    void observe(Observation o, uint32_t now);

    bool qualified() const { return qualified_; }

    // Public for tests.
    uint32_t graceMs() const;
    uint32_t marginMs() const;

private:
    void startInterval(uint32_t now);

    uint32_t pollPeriodMs_;
    uint8_t failsafeDelayTenths_;
    bool failsafeDelayKnown_;

    bool intervalOpen_;
    uint32_t deadline_;
    bool sawAsserted_;
    bool qualified_;
};

class InavQualification
{
public:
    InavQualification()
        : qualified_(false) {}

    void redetected() { qualified_ = false; }

    // ARMING_DISABLED_RC_LINK is not maintained while armed, so qualification
    // waits for a disarm. Monotonic: only redetected() clears it.
    void observe(bool armed, bool rcLinkDisabled)
    {
        if (!armed && !rcLinkDisabled)
        {
            qualified_ = true;
        }
    }

    bool qualified() const { return qualified_; }

private:
    bool qualified_;
};
