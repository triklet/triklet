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

// The detection window, 30 s: how long the bridge listens for its paired
// cameras, once per power-up. A camera heard inside it is detected until the
// next power-up; one that is not, is not.
const uint32_t kDetectionWindowMs = 30UL * 1000UL;

// Filled at cameraStackRadioBegin(), not in a constructor, which may not depend
// on another global. Nothing here names a driver; the record's model chooses it.
CameraDrivers gDrivers;
CameraScan gScan(gDrivers);
CameraSet gSet(gScan, kDetectionWindowMs);
ActiveCamera gActive(gSet, gDrivers);
CameraTruth gTruth;
CameraActions gActions(gActive, gTruth);
Pairing gPairing(gSet, gDrivers, gActive, gScan);

// Set at cameraStackBegin(); the Setup verbs commit through it.
ConfigRuntime *gRuntime = nullptr;

// This boot loaded the camera function off (cameraFunctionGated).
bool gGated = false;

// This boot loaded the lazy start on.
bool gLazy = false;

// The pass's quiet, for cameraStackQuiet() on the server's task; set once the
// pass's scan is published.
RtosWord<bool> gUpdatingHanded{false};

} // namespace

void cameraStackRadioBegin(int runLevel, int setupLevel)
{
    // Before the stack: the registry is what selection and the bind ask, and an
    // empty one would make every paired camera ineligible.
    cameraRadioAddDrivers(gDrivers);
    cameraRadioBegin(runLevel, setupLevel);
}

void cameraStackBegin(ConfigRuntime &runtime)
{
    gRuntime = &runtime;
    // Read once, here, and never again this boot.
    gGated = !runtime.document().bridge.cameraFunction;
    // Latched beside it, as stored; a gated boot runs no camera at all,
    // lazily or not, so the gate needs no second copy here.
    gLazy = runtime.document().bridge.lazyStart;
    // The set is restored either way: SETUP lists it, and a turned-off
    // function is not Remove.
    runtime.restoreSet(gSet);
    gActive.setLazy(gLazy);
    gActive.begin();
}

bool cameraFunctionGated()
{
    return gGated;
}

bool cameraLazyStart()
{
    return gLazy;
}

static void cameraStep(uint32_t now, bool setup, bool updating)
{
    // SETUP's scan policies from the pass that enters it.
    if (setup && gScan.enterSetup())
    {
        cameraDetailsEnterSetup();
        // Setup entry drops a Record press carried across a wake.
        gActive.dropPendingRecord();
    }

    // While an update holds the session the radio is quiet:
    // no scan of any policy (the RUN status scan among them), the active
    // camera's link closed and nothing dialled. Ahead of the camera-function
    // gate, since the upload waits on the fact either way (cameraStackQuiet);
    // a gated boot has nothing to quiet. A failed, abandoned or cancelled
    // update gives the session back and everything resumes on this pass.
    gScan.setUpdating(updating);
    gActive.setQuiet(updating, now);

    CameraScanFacts f;
    f.gated = gGated;
    f.lazy = gLazy;
    f.count = gSet.count();
    f.windowOpen = gSet.windowOpen(now);
    // Asked only where it can count: a gated boot's set walk would be discarded.
    f.wantsActiveReadiness = !gGated && gActive.wantsActiveReadiness();
    gScan.setPass(f);

    // A boot that found the camera function off runs NONE of what
    // follows (no selection, connect or truth), in RUN and SETUP.
    if (gGated)
    {
        return;
    }

    // A bind has the driver: Pairing takes its link events and ActiveCamera
    // waits. The truth does NOT wait; it reads the release and the
    // adoption, so the bind is a term in the pass, never a return above it.
    const bool binding = gPairing.busy();
    if (binding)
    {
        gPairing.update(now);
    }

    // The FC's camera-control permission gates only the controls' route, never
    // the connection or the truth.
    cameraUpdate(gActive, gActions, gTruth, now, binding);
}

void cameraStackUpdate(uint32_t now, bool setup, bool updating)
{
    // What the scan heard since the last pass, before anything reads it; then
    // the scan this pass asked for, for the worker.
    BleAdvert a;
    while (cameraRadioTakeAdvert(a))
    {
        gScan.hear(a);
    }
    gScan.update(now);
    cameraStep(now, setup, updating);
    cameraRadioPublishScan(gScan.want());
    // After the scan, so the word covers it: the pass's quiet is handed over.
    gUpdatingHanded.set(gScan.updating());
}

void cameraStackSettle(uint32_t now)
{
    // The camera step ran before the controls and Setup moved the selection;
    // the diagnostics and the OSD, next in the pass, read what this observes.
    if (!cameraFunctionGated())
    {
        cameraObserveActive(gActive, gTruth, now);
    }
}

bool cameraStackQuiet()
{
    // The pass's word first, then the worker's: a worker found idle before the
    // pass had closed the link could still be handed the dial it closed.
    return gUpdatingHanded.get() && cameraRadioQuiet();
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
    // ActiveCamera's, not a driver's: asking a driver would be a second answer
    // that could disagree.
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
    return CameraRequests::startDiscovery(!cameraFunctionGated(), gSet, gScan, now);
}

void cameraCloseDiscovery()
{
    gScan.closeDiscovery();
}

SetupRefusal cameraPair(const BleBond &bond, uint32_t now)
{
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
    // A gated boot listened to nothing, so it has no reading to call
    // current; a radio quiet for an update hears nothing, so the last reading
    // stands.
    return !gPairing.busy() && !gGated && !gScan.updating();
}

void cameraDiagInputs(DiagInputs &in)
{
    in.cameraStack = true;
    // The BLE host or its worker task did not start at boot: the bridge's own
    // failure, not a camera's.
    in.internalFault = !cameraRadioStarted();
    in.pairedCameras = gSet.count();
    in.anyCameraDetected = false;
    in.modelUnsupported = 0;
    for (uint8_t i = 0; i < gSet.count(); i++)
    {
        const CameraRecord *r = gSet.byPriority(i);
        in.anyCameraDetected = in.anyCameraDetected || gSet.detected(*r);
        // A model NO driver in this image serves; asked of the
        // registry, since one driver's refusal is not the image's (the
        // record's model chooses the driver).
        if (!gDrivers.canServe(*r))
        {
            in.modelUnsupported = (uint8_t)(in.modelUnsupported | (uint8_t)(1u << (r->slot - 1)));
        }
    }
    in.availabilityCurrent = cameraAvailabilityCurrent();
    in.cameraListening = gActive.listening();
    // Camera bridge turned off: this boot's value, not the document's; a
    // change the Bridge card committed waits for the next start.
    in.cameraFunctionOff = cameraFunctionGated();
    const CameraTruthState s = gTruth.state();
    // An active camera not providing usable current state. With no slot held
    // there is none: an empty or unselected set is the inactive paired cameras
    // diagnostic's business and raises Unconfigured, never a fault.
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
