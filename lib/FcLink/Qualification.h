#pragma once

#include <stdint.h>

enum class Observation : uint8_t
{
    Failed,
    GuardAsserted,
    GuardClear,
};

static const uint32_t kFcPollPeriodMs = 100;

class BetaflightQualification
{
public:
    explicit BetaflightQualification(uint32_t pollPeriodMs = kFcPollPeriodMs);

    void redetected();

    void setFailsafeDelay(uint8_t tenths);
    void failsafeDelayUnavailable();

    void observe(Observation o, uint32_t now);

    bool qualified() const { return qualified_; }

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
