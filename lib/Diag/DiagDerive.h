#pragma once

#include <stdint.h>

#include "Diagnostics.h"
#include "FcState.h"
#include "LoadResult.h"

// The condition set derived once per pass from the producers' state. The rules
// are here; src/'s diagService only gathers the inputs. The inputs are the
// producers' own enums, so a value added without a row here fails the build
// (-Werror=switch).

struct DiagInputs
{
    FcState fc;      // Identifying is not yet a condition; NotIdentified is identification's terminal state
    bool osdCapable; // the capability probe's answer; read when fc is Supported
    bool osdSend;    // the OSD send preference
    bool rcCurrent;  // FcLink::rcCurrent(): a valid, recent sample; read when fc is Supported
    LoadResult configLoad;
    LoadResult pairLoad;
    uint8_t pairingIntegrityLost; // a pair record whose bond is gone: one bit per slot, slot 1 in bit 0
    bool setupServiceFailed;      // the AP or the server failed to start in SETUP
    bool internalFault;

    // The camera rows. A gatherer with no camera stack (the SITL harness)
    // leaves cameraStack false and the rows derive clear: nothing has been
    // asked of a camera.
    bool cameraStack;
    uint8_t pairedCameras;    // an empty set is Unconfigured, never a fault
    bool anyCameraDetected;   // any member of the detected set
    bool availabilityCurrent; // false while a bind or an update holds the radio, or the camera function is off this boot: the last reading stands
    bool cameraListening;     // the active-camera choice still listening on entering RUN: nothing is judged absent yet
    bool activeOffline;       // the active camera CONNECTING, CAM STALE or CAM LOST
    uint8_t activeTruthState; // that sub-state, carried in detail as the camera layer's value
    bool bridgeHolds;         // closed by the bridge's own act: a bind, its restore, an update; ActiveCameraOffline suppressed
    bool activeStandby;       // The lazy start holds the camera back by choice: ActiveCameraOffline suppressed
    uint8_t modelUnsupported; // one bit per slot, a model no driver in this image serves
    bool cameraFunctionOff;   // the camera function is off this boot, nothing is asked of a camera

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

    // Clears `out` and raises what the inputs say. Kept between passes: the
    // was-the-FC-ever-identified bit, and the camera absence row's last current
    // reading, which stands while a bind suspends availability.
    void derive(const DiagInputs &in, Diagnostics &out);

    bool fcEverSupported() const { return fcEverSupported_; }

private:
    bool fcEverSupported_;
    bool noCameraHeard_;
};
