#pragma once

#include <stdint.h>

#include "CameraSlots.h"

// What is wrong, described once for the Setup page, the indicator and the OSD.
// Rebuilt each pass, so a cleared condition is simply not raised again. No
// subsystem's behaviour reads it.

// An empty paired set is Unconfigured, an FC without custom elements
// Unsupported, a camera never observed Unknown; none is Failed.
enum class CapabilityState : uint8_t
{
    Operational,
    Failed,
    Unsupported,
    Unconfigured,
    Disabled,
    Unknown,
};

// Every consumer switches with -Werror=switch, so a new condition must be
// given its class, guidance and attention.
enum class Condition : uint8_t
{
    FcNeverDetected,
    FcStoppedAnswering,
    FcUnsupportedVariant, // neither Betaflight nor INAV
    FcUnsupportedVersion, // below the version floor
    OsdUnavailable,
    NoRcData,
    NoCameraDetectable,
    ActiveCameraOffline,
    CameraModelUnsupported, // per slot
    PairingIntegrity,       // per slot
    CameraFunctionOff,      // Disabled, never a fault
    ConfigReset,
    PairingLost,
    StorageDegraded,
    SetupServiceFailed,
    InternalFault, // last: sizes kConditionCount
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

// A per-slot condition can be active once per camera slot; every other once.
// Not constexpr: the device toolchain allows only a single-return body.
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
    SystemConfiguration,   // bridge software or persistent state
    ProtocolCompatibility, // the FC answers; required behaviour is absent
    Communication,         // FC transport unavailable
    ServiceDegraded,       // another bridge service is unavailable
};

// Which guidance a condition asks for; the texts are the Setup page's. None
// where no corrective action is identifiable.
enum class GuidanceId : uint8_t
{
    None,
    EnableMspOnThisUart, // also the installation's first check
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

// Active::detail, per condition; zero for a condition not named below.

enum class OsdUnavailableWhy : uint8_t
{
    Capability, // the FC build has no custom elements
    Transport,  // the writes are not arriving
};

// An unestablished reason is the Unknown state, not a value here.
enum class NoRcDataWhy : uint8_t
{
    FcUnavailable, // no usable FC path, so no channel data can arrive
    FcReportsNone, // the FC answers and reports no current channel data
};

// StorageDegraded: a mask of the documents whose redundancy is gone.
// ActiveCameraOffline: the camera layer's own sub-state.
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

    // Every distinct identity fits, so nothing is ever evicted.
    static const uint8_t kMaxActive =
        kConditionCount + kPerSlotConditions * (kCameraSlots - 1);

    Diagnostics()
        : count_(0) {}

    // The only way a condition ends.
    void clear() { count_ = 0; }

    // Identity is the condition, plus its slot for a per-slot one. Raising one
    // already held replaces it.
    void raise(Condition c, CapabilityState s, uint8_t detail = 0);

    uint8_t count() const { return count_; }
    const Active &at(uint8_t i) const { return entries_[i]; }

    bool active(Condition c) const { return find(c) != nullptr; }

    // The first entry for a per-slot condition; walk the set for the others.
    const Active *find(Condition c) const;

    // Same entries in any order.
    bool operator==(const Diagnostics &o) const;
    bool operator!=(const Diagnostics &o) const { return !(*this == o); }

    // The indicator shows this ahead of everything, SETUP included.
    bool internalFault() const { return active(Condition::InternalFault); }

    // Nothing answers over MSP, never or no longer: what the indicator shows
    // red.
    bool mspSilent() const
    {
        return active(Condition::FcNeverDetected) || active(Condition::FcStoppedAnswering);
    }

    // The Setup header's summary: a capability the configuration needs is
    // unavailable. Unconfigured and Disabled states do not count.
    bool attentionRequired() const;

    // Priority is a function of the class alone.
    static DiagClass classOf(Condition c);

    // Lower sorts first.
    static uint8_t priorityOf(DiagClass k);

    static GuidanceId guidanceFor(Condition c);

private:
    Active entries_[kMaxActive];
    uint8_t count_;
};
