#include "CameraStack.h"

#include "ActiveCamera.h"
#include "CameraActions.h"
#include "CameraDetails.h"
#include "CameraDrivers.h"
#include "CameraPump.h"
#include "CameraRadio.h"
#include "CameraRequests.h"
#include "CameraScan.h"
#include "CameraSet.h"
#include "ConfigRuntime.h"
#include "RtosWord.h"

namespace
{
const uint32_t kDetectionWindowMs = 30UL * 1000UL;

CameraDrivers gDrivers;
CameraScan gScan(gDrivers);
CameraSet gSet(gScan, kDetectionWindowMs);
ActiveCamera gActive(gSet, gDrivers);
CameraTruth gTruth;
CameraActions gActions(gActive, gTruth);
Pairing gPairing(gSet, gDrivers, gActive, gScan);

ConfigRuntime *gRuntime = nullptr;

bool gGated = false;

bool gLazy = false;

RtosWord<bool> gQuietHanded{false};

RtosWord<bool> gStopped{false};

bool gRadioOwed = false;
int gOwedRunLevel = 0;
int gOwedSetupLevel = 0;

bool gStoreOnlyInSetup = false;

void setLostBonds()
{
    gSet.setUnusable(gRuntime->reconciliation().integrity);
}

void beginOwedRadio()
{
    if (!gRadioOwed || gGated)
    {
        return;
    }
    gRadioOwed = false;
    cameraRadioBegin(gOwedRunLevel, gOwedSetupLevel);
    if (cameraRadioStarted())
    {
        gRuntime->markLostBonds();
        setLostBonds();
    }
}

} // namespace

void cameraStackRadioBegin(int runLevel, int setupLevel)
{
    cameraRadioAddDrivers(gDrivers);
    cameraRadioBegin(runLevel, setupLevel);
}

void cameraStackRadioWhenNeeded(int runLevel, int setupLevel)
{
    cameraRadioAddDrivers(gDrivers);
    gOwedRunLevel = runLevel;
    gOwedSetupLevel = setupLevel;
    gRadioOwed = true;
}

void cameraStackStoreWritesOnlyInSetup()
{
    gStoreOnlyInSetup = true;
    cameraRadioRefuseStoreWrites(true);
}

void cameraStackBegin(ConfigRuntime &runtime)
{
    gRuntime = &runtime;
    gGated = !runtime.document().bridge.cameraFunction;
    gLazy = runtime.document().bridge.lazyStart;
    runtime.restoreSet(gSet);
    gActive.setLazy(gLazy);
    gActive.begin();
}

bool cameraStackReconcileBonds()
{
    if (gStopped.get() || !cameraRadioStarted())
    {
        return false;
    }
    gRuntime->reconcileBonds();
    setLostBonds();
    return true;
}

bool cameraFunctionGated()
{
    return gGated;
}

bool cameraLazyStart()
{
    return gLazy;
}

static void cameraStep(uint32_t now, bool setup, bool quiet)
{
    if (setup && gScan.enterSetup())
    {
        cameraDetailsEnterSetup();
        gActive.dropPendingRecord();
    }

    gScan.setUpdating(quiet);
    gActive.setQuiet(quiet, now);

    CameraScanFacts f;
    f.gated = gGated;
    f.lazy = gLazy;
    f.count = gSet.count();
    f.windowOpen = gSet.windowOpen(now);
    f.wantsActiveReadiness = !gGated && gActive.wantsActiveReadiness();
    gScan.setPass(f);

    if (gGated)
    {
        return;
    }

    const bool binding = gPairing.busy();
    if (binding)
    {
        gPairing.update(now);
    }

    cameraUpdate(gActive, gActions, gTruth, now, binding);
}

void cameraStackUpdate(uint32_t now, bool setup, bool quiet)
{
    if (gStopped.get())
    {
        return;
    }
    if (gStoreOnlyInSetup)
    {
        cameraRadioRefuseStoreWrites(!setup);
    }
    if (gSet.count() != 0)
    {
        beginOwedRadio();
    }

    BleAdvert a;
    while (cameraRadioTakeAdvert(a))
    {
        gScan.hear(a);
    }
    gScan.update(now);
    cameraStep(now, setup, quiet);
    cameraRadioPublishScan(gScan.want());
    gQuietHanded.set(gScan.updating());
}

void cameraStackSettle(uint32_t now)
{
    if (!cameraFunctionGated() && !gStopped.get())
    {
        cameraObserveActive(gActive, gTruth, now);
    }
}

bool cameraStackStop(uint32_t boundMs)
{
    gRadioOwed = false;
    if (!cameraRadioStop(boundMs))
    {
        return false;
    }
    gStopped.set(true);
    return true;
}

bool cameraStackQuiet()
{
    return gStopped.get() || (gQuietHanded.get() && cameraRadioQuiet());
}

const CameraTruth &cameraTruth()
{
    return gTruth;
}

const CameraRecord *cameraActiveRecord()
{
    return gSet.bySlot(gActive.activeSlot());
}

CameraLinkState cameraActiveLink()
{
    return gActive.linkState();
}

CameraLazy cameraActiveLazy()
{
    return gActive.lazyState();
}

uint8_t cameraActivePriority()
{
    return (uint8_t)(gSet.priorityIndexOfSlot(gActive.activeSlot()) + 1);
}

SetupRefusal cameraStartDiscovery(uint32_t now)
{
    if (gStopped.get())
    {
        return SetupRefusal::Busy;
    }
    beginOwedRadio();
    return CameraRequests::startDiscovery(!cameraFunctionGated(), gSet, gScan, now);
}

void cameraCloseDiscovery()
{
    gScan.closeDiscovery();
}

SetupRefusal cameraPair(const BleBond &bond, uint32_t now)
{
    if (gStopped.get())
    {
        return SetupRefusal::Busy;
    }
    return CameraRequests::pair(!cameraFunctionGated(), gScan, gPairing, bond, now);
}

CommitResult cameraRemove(uint8_t slot)
{
    return CameraRequests::remove(*gRuntime, gActive, gSet, slot);
}

void cameraFollowConfig()
{
    gRuntime->syncSet(gSet);
}

const CameraSet &cameraSet()
{
    return gSet;
}

bool cameraAvailabilityCurrent()
{
    return !gPairing.busy() && !gGated && !gScan.updating();
}

void cameraDiagInputs(DiagInputs &in)
{
    in.cameraStack = true;
    in.internalFault = !cameraRadioStarted();
    in.pairedCameras = gSet.count();
    in.anyCameraDetected = false;
    in.modelUnsupported = 0;
    for (uint8_t i = 0; i < gSet.count(); i++)
    {
        const CameraRecord *r = gSet.byPriority(i);
        in.anyCameraDetected = in.anyCameraDetected || gSet.detected(*r);
        if (!gDrivers.canServe(*r))
        {
            in.modelUnsupported = (uint8_t)(in.modelUnsupported | (uint8_t)(1u << (r->slot - 1)));
        }
    }
    in.availabilityCurrent = cameraAvailabilityCurrent();
    in.cameraListening = gActive.listening();
    in.cameraFunctionOff = cameraFunctionGated();
    const CameraTruthState s = gTruth.state();
    in.activeOffline = gActive.activeSlot() != 0 && !cameraFactsValid(s);
    in.activeStandby = gActive.lazyState() == CameraLazy::Standby;
    in.activeTruthState = (uint8_t)s;
    in.bridgeHolds = gPairing.busy() || gScan.updating();
}

const Discovery &cameraDiscovery()
{
    return gScan.discovery();
}

const Pairing &cameraPairing()
{
    return gPairing;
}

bool cameraRecordPress(uint32_t now)
{
    return cameraRecordPress(gActive, gActions, now);
}

void cameraModePress(uint16_t enabledModes, uint32_t now)
{
    (void)gActions.changeMode(cameraActiveRecord(), enabledModes, now);
}

void cameraSwitchPress(uint32_t now)
{
    gActive.switchCamera(now);
}

void cameraRecordEdge(bool entering, uint32_t now)
{
    cameraRecordEdge(gActive, gActions, entering, now);
}

bool cameraModeRegion(uint16_t enabledModes, CameraMode region, uint32_t now)
{
    return gActions.setMode(cameraActiveRecord(), enabledModes, region, now);
}
