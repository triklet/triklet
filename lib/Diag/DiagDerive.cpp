#include "DiagDerive.h"

namespace
{

// An FC that answered once and has gone quiet, whether the link is still
// trying or has given up (NotIdentified, identification's terminal state).
bool fcGoneQuiet(FcState fc)
{
    switch (fc)
    {
    case FcState::Identifying:
    case FcState::NotIdentified:
        return true;
    case FcState::UnsupportedVariant:
    case FcState::UnsupportedVersion:
    case FcState::Supported:
        return false;
    }
    return false;
}

// One condition per slot whose bit is set, the slot as its detail.
void raisePerSlot(Diagnostics &out, uint8_t slotMask, Condition c, CapabilityState state)
{
    for (uint8_t slot = 1; slot <= kCameraSlots; slot++)
    {
        if (slotMask & (uint8_t)(1u << (slot - 1)))
        {
            out.raise(c, state, slot);
        }
    }
}

} // namespace

void DiagDerive::derive(const DiagInputs &in, Diagnostics &out)
{
    out.clear();

    if (in.fc == FcState::Supported)
    {
        fcEverSupported_ = true;
    }

    // The FC rows, communication and compatibility, one at most.
    switch (in.fc)
    {
    case FcState::Identifying:
        // Never identified is not yet a condition; one that answered before has
        // stopped answering (continuity was lost and identification runs
        // again).
        if (fcEverSupported_)
        {
            out.raise(Condition::FcStoppedAnswering, CapabilityState::Failed);
        }
        break;
    case FcState::NotIdentified:
        out.raise(fcEverSupported_ ? Condition::FcStoppedAnswering : Condition::FcNeverDetected,
                  CapabilityState::Failed);
        break;
    case FcState::UnsupportedVariant:
        out.raise(Condition::FcUnsupportedVariant, CapabilityState::Unsupported);
        break;
    case FcState::UnsupportedVersion:
        out.raise(Condition::FcUnsupportedVersion, CapabilityState::Unsupported);
        break;
    case FcState::Supported:
        break;
    }

    // The OSD row. The preference off is the configuration speaking
    // (Disabled); a supported FC without the custom-element mechanism is
    // Unsupported. The Transport trigger is not yet defined and is not raised.
    if (!in.osdSend)
    {
        out.raise(Condition::OsdUnavailable, CapabilityState::Disabled);
    }
    else if (in.fc == FcState::Supported && !in.osdCapable)
    {
        out.raise(Condition::OsdUnavailable, CapabilityState::Unsupported,
                  (uint8_t)OsdUnavailableWhy::Capability);
    }

    // The RC row. Binary: whether current RC data is HELD -- the sample's own
    // provenance (a valid sample inside FcLink's bound), never the monotonic
    // qualification, which cannot withdraw. An FC never identified has never
    // offered any; FcNeverDetected is the condition for that.
    if (in.fc == FcState::Supported && !in.rcCurrent)
    {
        out.raise(Condition::NoRcData, CapabilityState::Failed, (uint8_t)NoRcDataWhy::FcReportsNone);
    }
    else if (fcEverSupported_ && fcGoneQuiet(in.fc))
    {
        out.raise(Condition::NoRcData, CapabilityState::Failed, (uint8_t)NoRcDataWhy::FcUnavailable);
    }

    // The storage rows: a store that could use nothing is surfaced; one
    // snapshot lost names the document. A blank store lost nothing.
    if (in.configLoad == LoadResult::Reset)
    {
        out.raise(Condition::ConfigReset, CapabilityState::Failed);
    }
    if (in.pairLoad == LoadResult::Reset)
    {
        out.raise(Condition::PairingLost, CapabilityState::Failed);
    }
    uint8_t degraded = 0;
    if (in.configLoad == LoadResult::Degraded)
        degraded |= kStorageDocConfig;
    if (in.pairLoad == LoadResult::Degraded)
        degraded |= kStorageDocPair;
    if (degraded != 0)
    {
        out.raise(Condition::StorageDegraded, CapabilityState::Failed, degraded);
    }

    // Per slot, a pair record whose bond the key store no longer holds (the
    // load's reconciliation finds it): paired and unusable, the fix Remove and
    // pair again.
    raisePerSlot(out, in.pairingIntegrityLost, Condition::PairingIntegrity, CapabilityState::Failed);

    // The camera rows.
    if (in.cameraStack)
    {
        if (in.availabilityCurrent)
        {
            noCameraHeard_ = !in.anyCameraDetected;
        }
        // The absence row yields to the camera function being off: a silent
        // radio asked nothing of a camera, and calling one absent would invent
        // state. An EMPTY set is still Unconfigured, a different fact with a
        // different fix.
        if (in.cameraFunctionOff)
        {
            out.raise(Condition::CameraFunctionOff, CapabilityState::Disabled);
        }
        if (in.pairedCameras == 0)
        {
            out.raise(Condition::NoCameraDetectable, CapabilityState::Unconfigured);
        }
        else if (noCameraHeard_ && !in.cameraListening && !in.cameraFunctionOff)
        {
            out.raise(Condition::NoCameraDetectable, CapabilityState::Failed);
        }

        // A connection the bridge closed by its own act, released for a
        // pairing bind or kept quiet through a firmware update, is no fault,
        // and the OSD in SETUP raises no OFFLINE for it. The lazy start's
        // standby is the pilot's choice, not a fault; a wake is a connection in
        // flight and raises as one does.
        if (in.activeOffline && !in.bridgeHolds && !in.activeStandby)
        {
            out.raise(Condition::ActiveCameraOffline, CapabilityState::Failed, in.activeTruthState);
        }

        raisePerSlot(out, in.modelUnsupported, Condition::CameraModelUnsupported, CapabilityState::Unsupported);
    }

    if (in.setupServiceFailed)
    {
        out.raise(Condition::SetupServiceFailed, CapabilityState::Failed);
    }
    if (in.internalFault)
    {
        out.raise(Condition::InternalFault, CapabilityState::Failed);
    }
}
