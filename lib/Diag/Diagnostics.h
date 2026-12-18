#pragma once

#include <stdint.h>

#include "CameraSlots.h"

enum class CapabilityState : uint8_t
{
    Operational,
    Failed,
    Unsupported,
    Unconfigured,
    Disabled,
    Unknown,
};

enum class Condition : uint8_t
{
    FcNeverDetected,
    FcStoppedAnswering,
    FcUnsupportedVariant,
    FcUnsupportedVersion,
    OsdUnavailable,
    NoRcData,
    NoCameraDetectable,
    ActiveCameraOffline,
    CameraModelUnsupported,
    PairingIntegrity,
    CameraFunctionOff,
    ConfigReset,
    PairingLost,
    StorageDegraded,
    SetupServiceFailed,
    InternalFault,
};

static const uint8_t kConditionCount = (uint8_t)Condition::InternalFault + 1;

inline const char *conditionName(Condition c)
{
    switch (c)
    {
    case Condition::FcNeverDetected:
        return "FcNeverDetected";
    case Condition::FcStoppedAnswering:
        return "FcStoppedAnswering";
    case Condition::FcUnsupportedVariant:
        return "FcUnsupportedVariant";
    case Condition::FcUnsupportedVersion:
        return "FcUnsupportedVersion";
    case Condition::OsdUnavailable:
        return "OsdUnavailable";
    case Condition::NoRcData:
        return "NoRcData";
    case Condition::NoCameraDetectable:
        return "NoCameraDetectable";
    case Condition::ActiveCameraOffline:
        return "ActiveCameraOffline";
    case Condition::CameraModelUnsupported:
        return "CameraModelUnsupported";
    case Condition::PairingIntegrity:
        return "PairingIntegrity";
    case Condition::CameraFunctionOff:
        return "CameraFunctionOff";
    case Condition::ConfigReset:
        return "ConfigReset";
    case Condition::PairingLost:
        return "PairingLost";
    case Condition::StorageDegraded:
        return "StorageDegraded";
    case Condition::SetupServiceFailed:
        return "SetupServiceFailed";
    case Condition::InternalFault:
        return "InternalFault";
    }
    return "?";
}

inline const char *capabilityStateName(CapabilityState s)
{
    switch (s)
    {
    case CapabilityState::Operational:
        return "Operational";
    case CapabilityState::Failed:
        return "Failed";
    case CapabilityState::Unsupported:
        return "Unsupported";
    case CapabilityState::Unconfigured:
        return "Unconfigured";
    case CapabilityState::Disabled:
        return "Disabled";
    case CapabilityState::Unknown:
        return "Unknown";
    }
    return "?";
}

inline bool conditionIsPerSlot(Condition c)
{
    switch (c)
    {
    case Condition::CameraModelUnsupported:
    case Condition::PairingIntegrity:
        return true;

    case Condition::FcNeverDetected:
    case Condition::FcStoppedAnswering:
    case Condition::FcUnsupportedVariant:
    case Condition::FcUnsupportedVersion:
    case Condition::OsdUnavailable:
    case Condition::NoRcData:
    case Condition::NoCameraDetectable:
    case Condition::ActiveCameraOffline:
    case Condition::CameraFunctionOff:
    case Condition::ConfigReset:
    case Condition::PairingLost:
    case Condition::StorageDegraded:
    case Condition::SetupServiceFailed:
    case Condition::InternalFault:
        return false;
    }
    return false;
}

enum class DiagClass : uint8_t
{
    SystemConfiguration,
    ProtocolCompatibility,
    Communication,
    ServiceDegraded,
};

enum class GuidanceId : uint8_t
{
    None,
    EnableMspOnThisUart,
    CheckFcPowerAndTheLink,
    ShowDetectedAndSupported,
    ExplainNoRcData,
    ControlsStillWork,
    SetTheControlsUpAgain,
    RemoveAndPairAgain,
};

inline const char *guidanceName(GuidanceId g)
{
    switch (g)
    {
    case GuidanceId::None:
        return "None";
    case GuidanceId::EnableMspOnThisUart:
        return "EnableMspOnThisUart";
    case GuidanceId::CheckFcPowerAndTheLink:
        return "CheckFcPowerAndTheLink";
    case GuidanceId::ShowDetectedAndSupported:
        return "ShowDetectedAndSupported";
    case GuidanceId::ExplainNoRcData:
        return "ExplainNoRcData";
    case GuidanceId::ControlsStillWork:
        return "ControlsStillWork";
    case GuidanceId::SetTheControlsUpAgain:
        return "SetTheControlsUpAgain";
    case GuidanceId::RemoveAndPairAgain:
        return "RemoveAndPairAgain";
    }
    return "?";
}

enum class OsdUnavailableWhy : uint8_t
{
    Capability,
    Transport,
};

enum class NoRcDataWhy : uint8_t
{
    FcUnavailable,
    FcReportsNone,
};

static const uint8_t kStorageDocConfig = 1 << 0;
static const uint8_t kStorageDocPair = 1 << 1;

class Diagnostics
{
public:
    struct Active
    {
        Condition c;
        CapabilityState s;
        uint8_t detail;

        Active()
            : c(Condition::InternalFault), s(CapabilityState::Operational), detail(0) {}
        Active(Condition c, CapabilityState s, uint8_t detail)
            : c(c), s(s), detail(detail) {}
    };

    static const uint8_t kPerSlotConditions = 2;

    static const uint8_t kMaxActive =
        kConditionCount + kPerSlotConditions * (kCameraSlots - 1);

    Diagnostics()
        : count_(0) {}

    void clear() { count_ = 0; }

    void raise(Condition c, CapabilityState s, uint8_t detail = 0);

    uint8_t count() const { return count_; }
    const Active &at(uint8_t i) const { return entries_[i]; }

    bool active(Condition c) const { return find(c) != nullptr; }

    const Active *find(Condition c) const;

    bool operator==(const Diagnostics &o) const;
    bool operator!=(const Diagnostics &o) const { return !(*this == o); }

    bool internalFault() const { return active(Condition::InternalFault); }

    bool mspSilent() const
    {
        return active(Condition::FcNeverDetected) || active(Condition::FcStoppedAnswering);
    }

    bool attentionRequired() const;

    static DiagClass classOf(Condition c);

    static uint8_t priorityOf(DiagClass k);

    static GuidanceId guidanceFor(Condition c);

private:
    Active entries_[kMaxActive];
    uint8_t count_;
};
