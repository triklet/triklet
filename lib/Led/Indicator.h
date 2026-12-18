#pragma once

#include <stdint.h>

constexpr int kIndicatorNever = -1;

enum class IndicatorState : uint8_t
{
    InternalFault,
    Setup,
    RunFault,
    RunNormal,
};

inline IndicatorState indicatorStateFor(bool internalFault, bool setup, bool degraded)
{
    if (internalFault)
    {
        return IndicatorState::InternalFault;
    }
    if (setup)
    {
        return IndicatorState::Setup;
    }
    return degraded ? IndicatorState::RunFault : IndicatorState::RunNormal;
}

struct IndicatorRendering
{
    IndicatorState state;
    bool windowBlink;

    bool operator==(const IndicatorRendering &o) const
    {
        return state == o.state && windowBlink == o.windowBlink;
    }
};

inline IndicatorRendering indicatorRenderingFor(bool internalFault, bool setup, bool mspSilent,
                                                bool setupEntryEligible)
{
    const IndicatorState s = indicatorStateFor(internalFault, setup, mspSilent);
    return {s, setupEntryEligible && s == IndicatorState::RunNormal};
}

enum class IndicatorColour : uint8_t
{
    Green,
    Blue,
    Red,
};

class Indicator
{
public:
    Indicator()
        : held_{IndicatorState::RunNormal, false}, phase_(0), phaseStartedAt_(0),
          started_(false) {}

    void assertState(IndicatorRendering r)
    {
        if (r == held_ && started_)
        {
            return;
        }
        held_ = r;
        phase_ = 0;
        started_ = false;
    }

    IndicatorState state() const { return held_.state; }

    bool level() const { return (phase_ & 1) == 0; }

    IndicatorColour colour() const { return patternFor(held_).colour; }

    int update(uint32_t now);

private:
    static const uint32_t kCadenceMs = 600;
    static const uint32_t kSetupBlinkMs = 100;
    static const uint32_t kSetupPauseMs = 700;

    static const uint8_t kMaxPhases = 4;

    struct Pattern
    {
        uint8_t phases;
        uint32_t durationMs[kMaxPhases];
        IndicatorColour colour;
    };

    static Pattern cadenceBlink(IndicatorColour c)
    {
        return {2, {kCadenceMs, kCadenceMs, 0, 0}, c};
    }

    static Pattern patternFor(IndicatorRendering r)
    {
        switch (r.state)
        {
        case IndicatorState::InternalFault:
        case IndicatorState::RunFault:
            return cadenceBlink(IndicatorColour::Red);
        case IndicatorState::Setup:
            return {4, {kSetupBlinkMs, kSetupBlinkMs, kSetupBlinkMs, kSetupPauseMs}, IndicatorColour::Blue};
        case IndicatorState::RunNormal:
            if (r.windowBlink)
            {
                return cadenceBlink(IndicatorColour::Green);
            }
            return {1, {0, 0, 0, 0}, IndicatorColour::Green};
        }
        return {1, {0, 0, 0, 0}, IndicatorColour::Green};
    }

    IndicatorRendering held_;
    uint8_t phase_;
    uint32_t phaseStartedAt_;
    bool started_;
};
