#include "DiagDerive.h"

namespace
{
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

    switch (in.fc)
    {
    case FcState::Identifying:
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

    if (!in.osdSend)
    {
        out.raise(Condition::OsdUnavailable, CapabilityState::Disabled);
    }
    else if (in.fc == FcState::Supported && !in.osdCapable)
    {
        out.raise(Condition::OsdUnavailable, CapabilityState::Unsupported,
                  (uint8_t)OsdUnavailableWhy::Capability);
    }

    if (in.fc == FcState::Supported && !in.rcCurrent)
    {
        out.raise(Condition::NoRcData, CapabilityState::Failed, (uint8_t)NoRcDataWhy::FcReportsNone);
    }
    else if (fcEverSupported_ && fcGoneQuiet(in.fc))
    {
        out.raise(Condition::NoRcData, CapabilityState::Failed, (uint8_t)NoRcDataWhy::FcUnavailable);
    }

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

    raisePerSlot(out, in.pairingIntegrityLost, Condition::PairingIntegrity, CapabilityState::Failed);

    if (in.cameraStack)
    {
        if (in.availabilityCurrent)
        {
            noCameraHeard_ = !in.anyCameraDetected;
        }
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
