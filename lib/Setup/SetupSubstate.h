#pragma once

#include <stdint.h>

#include "Diagnostics.h"

// Which operation holds the session, Idle when none.
enum class SetupSubstate : uint8_t
{
    Idle,
    Pairing,
    FirmwareUpdate,
    // From before the erase until the restart; never left.
    FactoryReset,
};

// Implemented by app/SetupStage (on a lib/Rtos Claim) and the native
// suite. Callable from either task.

// One operation at a time: true when idle and now `want`'s. setupLeave() does
// nothing unless `held` holds it.
bool setupTryEnter(SetupSubstate want);
void setupLeave(SetupSubstate held);

SetupSubstate setupSubstate();

inline const char *setupSubstateName(SetupSubstate s)
{
    switch (s)
    {
    case SetupSubstate::Idle:
        return "Idle";
    case SetupSubstate::Pairing:
        return "Pairing";
    case SetupSubstate::FirmwareUpdate:
        return "FirmwareUpdate";
    case SetupSubstate::FactoryReset:
        return "FactoryReset";
    }
    return "?";
}

// The Setup header's coarse summary; the conditions travel beside it.
enum class HeaderSummary : uint8_t
{
    Setup,         // Setup: nothing else needs saying
    CheckWarnings, // Setup · check warnings
    FcProblem,     // Setup · FC problem
};

inline const char *headerSummaryName(HeaderSummary h)
{
    switch (h)
    {
    case HeaderSummary::Setup:
        return "Setup";
    case HeaderSummary::CheckWarnings:
        return "CheckWarnings";
    case HeaderSummary::FcProblem:
        return "FcProblem";
    }
    return "?";
}

// An FC problem outranks every warning: nothing on the page works without it.
inline HeaderSummary headerSummaryFor(const Diagnostics &d)
{
    if (d.active(Condition::FcNeverDetected) || d.active(Condition::FcStoppedAnswering) ||
        d.active(Condition::FcUnsupportedVariant) || d.active(Condition::FcUnsupportedVersion))
    {
        return HeaderSummary::FcProblem;
    }
    if (d.attentionRequired())
    {
        return HeaderSummary::CheckWarnings;
    }
    return HeaderSummary::Setup;
}
