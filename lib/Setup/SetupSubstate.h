#pragma once

#include <stdint.h>

#include "Diagnostics.h"

enum class SetupSubstate : uint8_t
{
    Idle,
    Pairing,
    FirmwareUpdate,
    FactoryReset,
};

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

enum class HeaderSummary : uint8_t
{
    Setup,
    CheckWarnings,
    FcProblem,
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
