#include "Diagnostics.h"

namespace
{

// The conditions that never ask for attention, whatever their state: excused
// from the Setup header's summary. The indicator reads mspSilent() instead.
//
// CameraModelUnsupported: a standing property of a stored record, not a
// capability that has gone away; it is not among the conditions that raise the
// fault indication.
//
// ActiveCameraOffline and NoCameraDetectable: a camera's availability is not
// the bridge's health. Both stay in the set for the OSD (OFFLINE) and the card.
//
// CameraFunctionOff: only ever raised Disabled; listed as well because a
// turned-off function is never a fault indication.
//
// Everything else stands on its STATE alone. That includes
// SetupServiceFailed, which is still attention: the page and the dialog read
// this same summary, and the presentations must never disagree.
bool everAsksForAttention(Condition c)
{
    switch (c)
    {
    case Condition::CameraModelUnsupported:
    case Condition::NoCameraDetectable:
    case Condition::ActiveCameraOffline:
    case Condition::CameraFunctionOff:
        return false;

    // PairingIntegrity: a paired camera whose material is gone is a record the
    // bridge can never use again, not a camera that is away.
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

// The six states are six different answers, and three of them are the
// configuration speaking, not a fault: an unassigned control, a disabled OSD or
// an empty camera set raises no fault indication. Operational can be raised
// deliberately (the OSD's `Sending`) and must not ask for attention.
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
    // For a per-slot condition the slot is half the identity.
    const bool perSlot = conditionIsPerSlot(c);

    for (uint8_t i = 0; i < count_; i++)
    {
        if (entries_[i].c == c && (!perSlot || entries_[i].detail == detail))
        {
            entries_[i] = Active(c, s, detail);
            return;
        }
    }

    // A full set means kMaxActive and conditionIsPerSlot have come apart
    // (every_distinct_identity_fits_at_once in test_diagnostics holds that).
    // The guard costs a dropped condition rather than memory past the array.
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
    // Identities are unique (raise() replaces): equal counts and every entry
    // present in the other is set equality.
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

    // OSD unavailable is Service Degraded, not Protocol / Compatibility,
    // although one source is a missing FC capability: the bridge's own OSD
    // service is what is degraded, and a missing OSD capability leaves the FC
    // status valid.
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

    // One guidance, two conditions: the page shows different values under the
    // same words.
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

    // No guidance is deliberate: guidance accompanies only a condition with an
    // identifiable corrective action. Storage degraded is repaired by the next
    // successful write, an offline camera by the bridge's own reconnection,
    // and guidance never invents a user step for one the bridge is taking. A
    // turned-off camera function is the user's choice.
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
