#include "SetupStage.h"

#include <new>
#include <stdlib.h>
#include <string.h>

#include "CameraStack.h"
#include "Claim.h"
#include "ConfigRuntime.h"
#include "RtosQueue.h"
#include "RtosWord.h"
#include "SetupApply.h"
#include "SetupPage.h"
#include "SnapshotJson.h"
#include "SnapshotPublish.h"

namespace
{

SetupSession gSession;

// Taken by the loop for a bind or a reset, by the server's task for an upload.
Claim<SetupSubstate, SetupSubstate::Idle> gHolder;

// Posted by the server's task and taken by the next pass. One deep: the
// server's token holds one request open until its reply is taken.
RtosQueue<SetupRequest, 1> gRequests;

// The reply the server's paused client is answered with later in the pass.
SetupReply gReply;
bool gReplied = false;

// The newest lease stamp from the server's task. The loop applies each new
// stamp once, so a stale one cannot cut short a lease IdentifyStart set.
RtosWord<uint32_t> gLeaseAt{0};
uint32_t gLeaseApplied = 0;

SnapshotGatherer gPage;
SnapshotPublisher gPublisher;
bool gApplied = false; // a request ran this pass: the publish step sends at once

// Set at setupStageBegin(); requests apply through it.
ConfigRuntime *gRuntime = nullptr;

// Set by the first Setup pass and never cleared: nothing leaves Setup but a
// restart.
bool gInSetup = false;

// The newest document as JSON: the loop task streams it, the server's task
// copies it for /api/status. Allocated at the first publication; a boot that
// never enters Setup never reads it. The pointer and the length are written and
// copied only under gJsonHeld, which neither side waits for.
char *gJson = nullptr;
uint16_t gJsonLen = 0;
Claim<bool, false> gJsonHeld;
RtosWord<bool> gJsonFailed{false}; // the last allocation attempt failed; the next pass tries again

bool haveBuffer()
{
    if (gJson == nullptr)
    {
        gJson = new (std::nothrow) char[kSnapshotJsonBytes];
    }
    gJsonFailed.set(gJson == nullptr);
    return gJson != nullptr;
}

// The gatherer is Setup's, shared with the SITL harness.
void gather(uint32_t now, SnapshotSources &src, const Diagnostics &diag)
{
    src.now = now;
    src.substate = setupSubstate();
    src.active = cameraActiveRecord();
    src.activePriority = cameraActivePriority();
    src.truth = &cameraTruth();
    src.activeLink = cameraActiveLink();
    src.activeLazy = cameraActiveLazy();
    src.set = &cameraSet();
    src.availabilityCurrent = cameraAvailabilityCurrent();
    src.bonds = gRuntime->bondCount();
    src.discovery = &cameraDiscovery();
    src.pairing = &cameraPairing();
    src.identify = &gSession.identify;
    src.identifyAction = gSession.identifyAction;
    src.controlEvents = gSession.controlEvents;
    src.cameraFunctionAtBoot = !cameraFunctionGated();
    src.lazyStartAtBoot = cameraLazyStart();
    gPage.gather(src, gRuntime->document(), gRuntime->pairs(), diag);
}

// `force`: publish even a document whose clocks alone moved, so a request's
// reply and the next frame agree.
bool publish(uint32_t now, bool force)
{
    if (!gJsonHeld.take(true))
    {
        return false; // a copy is being made; the next due pass writes
    }
    uint32_t digest = 0;
    uint16_t n = 0;
    if (haveBuffer())
    {
        // One that did not fit is not published (test_setup holds that it fits).
        n = writeSnapshotJson(gPage.snapshot(), gJson, kSnapshotJsonBytes, &digest);
        gJsonLen = n;
    }
    gJsonHeld.give(true);
    return n != 0 && gPublisher.admit(now, digest, force);
}

} // namespace

void setupStageBegin(ConfigRuntime &runtime)
{
    gRuntime = &runtime;
    gRequests.begin();
}

void setupStageUpdate(uint32_t now, const ControlSample *sample)
{
    gInSetup = true;

    // Before the clock runs and before a request, which may start a new lease.
    const uint32_t leaseAt = gLeaseAt.get();
    if (leaseAt != gLeaseApplied)
    {
        gLeaseApplied = leaseAt;
        gSession.identify.refreshLease(leaseAt);
    }

    // Every pass, so a sample arriving between publications is not missed.
    if (sample != nullptr)
    {
        gPage.noteSample(*sample, now);
        // The monitor's qualified samples feed the detector. They
        // reach no camera: setupControlsLive() is false while it runs.
        gSession.identify.update(*sample, now); // ends in tick(), so the clock ran
    }
    else
    {
        // The Identify acquisition timeout and its lease must fire when
        // MSP_RC has STOPPED, when update() is not called.
        gSession.identify.tick(now);
    }

    // A bind that is over no longer holds the session; the one place, before
    // the request and snapshot below ask who does.
    if (!cameraPairing().busy())
    {
        setupLeave(SetupSubstate::Pairing);
    }

    SetupRequest request;
    gApplied = gRequests.receive(request, 0);
    if (gApplied)
    {
        gReply = applySetup(gSession, *gRuntime, request, now);
        gReplied = true;
    }
}

bool setupStageDue(uint32_t now)
{
    return gPublisher.due(now, gApplied);
}

const SetupSnapshot *setupStagePublish(uint32_t now, SnapshotSources &src, const Diagnostics &diag)
{
    gather(now, src, diag);
    return publish(now, gApplied) ? &gPage.snapshot() : nullptr;
}

SetupSubstate setupSubstate()
{
    return gHolder.holder();
}

bool setupTryEnter(SetupSubstate want)
{
    return gHolder.take(want);
}

void setupLeave(SetupSubstate held)
{
    gHolder.give(held);
}

// The verbs applySetup() reaches (SetupApply.h), bound to the camera stack.
SetupRefusal setupStartDiscovery(uint32_t now)
{
    return cameraStartDiscovery(now);
}

void setupCloseDiscovery()
{
    cameraCloseDiscovery();
}

SetupRefusal setupPairCamera(const BleBond &bond, uint32_t now)
{
    return cameraPair(bond, now);
}

CommitResult setupRemoveCamera(uint8_t slot)
{
    return cameraRemove(slot);
}

void setupCamerasSaved()
{
    cameraFollowConfig();
}

bool setupStageReceive(const SetupRequest &r)
{
    return gRequests.send(r);
}

bool setupTakeReply(SetupReply &out)
{
    if (!gReplied)
    {
        return false;
    }
    out = gReply;
    gReplied = false;
    return true;
}

const char *setupPublishedJson(uint16_t &len, uint32_t &seq)
{
    seq = gPublisher.seq();
    len = gJsonLen;
    return len != 0 ? gJson : "";
}

char *setupStatusCopy(uint16_t &len, RouteError &why)
{
    len = 0;
    if (gJsonFailed.get())
    {
        why = RouteError::NoMemory;
        return nullptr;
    }
    if (!gJsonHeld.take(true))
    {
        why = RouteError::Busy;
        return nullptr;
    }
    const uint16_t n = gJsonLen;
    char *const copy = n != 0 ? static_cast<char *>(malloc(n)) : nullptr;
    if (copy != nullptr)
    {
        memcpy(copy, gJson, n);
        len = n;
    }
    else
    {
        why = n == 0 ? RouteError::NotPublished : RouteError::NoMemory;
    }
    gJsonHeld.give(true);
    return copy;
}

bool setupStageFailed()
{
    return gJsonFailed.get();
}

void setupNoteControlEvent(ControlAction action, const ControlEvent &ev, uint32_t now)
{
    if (!gInSetup || ev.kind == ControlEventKind::None)
    {
        return;
    }
    ControlEventRecord &r = gSession.controlEvents[(uint8_t)action];
    r.ev = ev;
    r.atMs = now;
    // Undelivered until the routing gate says otherwise in this pass; clearing
    // here keeps "happened" and "sent" from describing different events.
    r.sent = false;
}

void setupNotePressSent(ControlAction action, const ControlEvent &ev)
{
    if (!gInSetup || ev.kind == ControlEventKind::None)
    {
        return;
    }
    gSession.controlEvents[(uint8_t)action].sent = true;
}

bool setupControlsLive()
{
    return gInSetup && cameraActiveRecord() != nullptr && !gSession.identify.active();
}

void setupNoteIdentifyLease(uint32_t at)
{
    gLeaseAt.set(at);
}
