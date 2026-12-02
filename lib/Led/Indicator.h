#pragma once

#include <stdint.h>

// update()'s answer for a pattern that never changes again.
constexpr int kIndicatorNever = -1;

// The local status indicator's states in priority order. The engine is pure;
// the backend realises a level and a colour.

enum class IndicatorState : uint8_t
{
    InternalFault, // outranks Setup: Setup itself cannot function
    Setup,         // SETUP latched, the AP up or being raised
    RunFault,      // RUN, and at least one degraded condition
    RunNormal,     // RUN, and none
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

// A state, and whether RunNormal is rendered as the Setup-entry window blink.
struct IndicatorRendering
{
    IndicatorState state;
    bool windowBlink;

    bool operator==(const IndicatorRendering &o) const
    {
        return state == o.state && windowBlink == o.windowBlink;
    }
};

// The window blink applies to RunNormal only, so a window edge under a fault or
// in SETUP does not restart the pattern. In RUN only MSP silence is degraded.
inline IndicatorRendering indicatorRenderingFor(bool internalFault, bool setup, bool mspSilent,
                                                bool setupEntryEligible)
{
    const IndicatorState s = indicatorStateFor(internalFault, setup, mspSilent);
    return {s, setupEntryEligible && s == IndicatorState::RunNormal};
}

// What a multicolour part shows; a single-colour part shows the level alone.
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

    // Re-asserting the held value is a no-op, or a blink would hold solid on.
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

    // Even phases on, odd off.
    bool level() const { return (phase_ & 1) == 0; }

    IndicatorColour colour() const { return patternFor(held_).colour; }

    // Ms until the next call, or kIndicatorNever. Safe to call early.
    int update(uint32_t now);

private:
    // The midpoint of StickGesture's dwell band (300 to 900 ms).
    static const uint32_t kCadenceMs = 600;
    static const uint32_t kSetupBlinkMs = 100;
    static const uint32_t kSetupPauseMs = 700;

    static const uint8_t kMaxPhases = 4;

    struct Pattern
    {
        uint8_t phases;                  // 1 means the level never changes
        uint32_t durationMs[kMaxPhases]; // even index on-phase, odd off-phase
        IndicatorColour colour;
    };

    // A single-colour part cannot tell the window blink from a fault.
    static Pattern cadenceBlink(IndicatorColour c)
    {
        return {2, {kCadenceMs, kCadenceMs, 0, 0}, c};
    }

    // Every pattern starts lit; a dark-start row needs a field.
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
        return {1, {0, 0, 0, 0}, IndicatorColour::Green}; // unreachable; -Werror=switch keeps it so
    }

    IndicatorRendering held_;
    uint8_t phase_;
    uint32_t phaseStartedAt_;
    bool started_;
};
