#pragma once

#include <stdint.h>

#include "Diagnostics.h"
#include "FcState.h"
#include "LoadResult.h"

struct DiagInputs
{
    FcState fc;
    bool osdCapable;
    bool osdSend;
    bool rcCurrent;
    LoadResult configLoad;
    LoadResult pairLoad;
    uint8_t pairingIntegrityLost;
    bool setupServiceFailed;
    bool internalFault;

    bool cameraStack;
    uint8_t pairedCameras;
    bool anyCameraDetected;
    bool availabilityCurrent;
    bool cameraListening;
    bool activeOffline;
    uint8_t activeTruthState;
    bool bridgeHolds;
    bool activeStandby;
    uint8_t modelUnsupported;
    bool cameraFunctionOff;

    DiagInputs()
        : fc(FcState::Identifying), osdCapable(false), osdSend(true), rcCurrent(false),
          configLoad(LoadResult::Ok), pairLoad(LoadResult::Ok), pairingIntegrityLost(0),
          setupServiceFailed(false), internalFault(false), cameraStack(false), pairedCameras(0),
          anyCameraDetected(false), availabilityCurrent(true), cameraListening(false),
          activeOffline(false), activeTruthState(0), bridgeHolds(false), activeStandby(false), modelUnsupported(0),
          cameraFunctionOff(false)
    {
    }
};

class DiagDerive
{
public:
    DiagDerive()
        : fcEverSupported_(false), noCameraHeard_(false) {}

    void derive(const DiagInputs &in, Diagnostics &out);

    bool fcEverSupported() const { return fcEverSupported_; }

private:
    bool fcEverSupported_;
    bool noCameraHeard_;
};
