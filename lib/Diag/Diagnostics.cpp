#include "Diagnostics.h"

namespace
{
bool everAsksForAttention(Condition c)
{
    switch (c)
    {
    case Condition::CameraModelUnsupported:
    case Condition::NoCameraDetectable:
    case Condition::ActiveCameraOffline:
    case Condition::CameraFunctionOff:
        return false;

    case Condition::FcNeverDetected:
    case Condition::FcStoppedAnswering:
    case Condition::FcUnsupportedVariant:
    case Condition::FcUnsupportedVersion:
    case Condition::OsdUnavailable:
    case Condition::NoRcData:
    case Condition::PairingIntegrity:
    case Condition::ConfigReset:
    case Condition::PairingLost:
    case Condition::StorageDegraded:
    case Condition::SetupServiceFailed:
    case Condition::InternalFault:
        return true;
    }
    return true;
}

bool stateAsksForAttention(CapabilityState s)
{
    switch (s)
    {
    case CapabilityState::Failed:
    case CapabilityState::Unsupported:
    case CapabilityState::Unknown:
        return true;

    case CapabilityState::Operational:
    case CapabilityState::Unconfigured:
    case CapabilityState::Disabled:
        return false;
    }
    return false;
}

} // namespace

void Diagnostics::raise(Condition c, CapabilityState s, uint8_t detail)
{
    const bool perSlot = conditionIsPerSlot(c);

    for (uint8_t i = 0; i < count_; i++)
    {
        if (entries_[i].c == c && (!perSlot || entries_[i].detail == detail))
        {
            entries_[i] = Active(c, s, detail);
            return;
        }
    }

    if (count_ >= kMaxActive)
    {
        return;
    }

    entries_[count_++] = Active(c, s, detail);
}

const Diagnostics::Active *Diagnostics::find(Condition c) const
{
    for (uint8_t i = 0; i < count_; i++)
    {
        if (entries_[i].c == c)
        {
            return &entries_[i];
        }
    }
    return nullptr;
}

bool Diagnostics::operator==(const Diagnostics &o) const
{
    if (count_ != o.count_)
    {
        return false;
    }
    for (uint8_t i = 0; i < count_; i++)
    {
        const Active &a = entries_[i];
        bool found = false;
        for (uint8_t j = 0; j < o.count_ && !found; j++)
        {
            const Active &b = o.entries_[j];
            found = a.c == b.c && a.s == b.s && a.detail == b.detail;
        }
        if (!found)
        {
            return false;
        }
    }
    return true;
}

bool Diagnostics::attentionRequired() const
{
    for (uint8_t i = 0; i < count_; i++)
    {
        if (!stateAsksForAttention(entries_[i].s))
        {
            continue;
        }
        if (everAsksForAttention(entries_[i].c))
        {
            return true;
        }
    }
    return false;
}

DiagClass Diagnostics::classOf(Condition c)
{
    switch (c)
    {
    case Condition::FcNeverDetected:
    case Condition::FcStoppedAnswering:
        return DiagClass::Communication;

    case Condition::FcUnsupportedVariant:
    case Condition::FcUnsupportedVersion:
        return DiagClass::ProtocolCompatibility;

    case Condition::OsdUnavailable:
    case Condition::NoRcData:
    case Condition::NoCameraDetectable:
    case Condition::ActiveCameraOffline:
    case Condition::CameraModelUnsupported:
    case Condition::PairingIntegrity:
    case Condition::CameraFunctionOff:
    case Condition::SetupServiceFailed:
        return DiagClass::ServiceDegraded;

    case Condition::ConfigReset:
    case Condition::PairingLost:
    case Condition::StorageDegraded:
    case Condition::InternalFault:
        return DiagClass::SystemConfiguration;
    }
    return DiagClass::ServiceDegraded;
}

uint8_t Diagnostics::priorityOf(DiagClass k)
{
    switch (k)
    {
    case DiagClass::SystemConfiguration:
        return 1;
    case DiagClass::ProtocolCompatibility:
        return 2;
    case DiagClass::Communication:
        return 3;
    case DiagClass::ServiceDegraded:
        return 4;
    }
    return 4;
}

GuidanceId Diagnostics::guidanceFor(Condition c)
{
    switch (c)
    {
    case Condition::FcNeverDetected:
        return GuidanceId::EnableMspOnThisUart;

    case Condition::FcStoppedAnswering:
        return GuidanceId::CheckFcPowerAndTheLink;

    case Condition::FcUnsupportedVariant:
    case Condition::FcUnsupportedVersion:
        return GuidanceId::ShowDetectedAndSupported;

    case Condition::OsdUnavailable:
        return GuidanceId::ControlsStillWork;

    case Condition::NoRcData:
        return GuidanceId::ExplainNoRcData;

    case Condition::ConfigReset:
        return GuidanceId::SetTheControlsUpAgain;

    case Condition::PairingIntegrity:
        return GuidanceId::RemoveAndPairAgain;

    case Condition::CameraFunctionOff:
    case Condition::NoCameraDetectable:
    case Condition::ActiveCameraOffline:
    case Condition::CameraModelUnsupported:
    case Condition::PairingLost:
    case Condition::StorageDegraded:
    case Condition::SetupServiceFailed:
    case Condition::InternalFault:
        return GuidanceId::None;
    }
    return GuidanceId::None;
}
