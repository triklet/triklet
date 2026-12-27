#include "SetupStage.h"

#include <new>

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
struct Session
{
    SetupSession setup;
    RtosQueue<SetupRequest, 1> requests;
    SetupRequest taken;
    SnapshotGatherer page;
};

RtosWord<Session *> gSessionWord{nullptr};
Session *gSession = nullptr;

Claim<SetupSubstate, SetupSubstate::Idle> gHolder;

SetupReply gReply;
bool gReplied = false;

RtosWord<uint32_t> gLeaseAt{0};
uint32_t gLeaseApplied = 0;

SnapshotPublisher gPublisher;
bool gApplied = false;
bool gHeld = false;

ConfigRuntime *gRuntime = nullptr;
SetupStageCut gCut;

uint16_t gDocLen = 0;
uint32_t gGeneration = 0;
RtosWord<bool> gAllocFailed{false};
uint32_t gFailedAt = 0;

bool allocationDue(uint32_t now)
{
    return !gAllocFailed.get() || now - gFailedAt >= kSnapshotPublishMs;
}

void noteAllocation(bool ok, uint32_t now)
{
    gAllocFailed.set(!ok);
    gFailedAt = now;
}

bool haveSession(uint32_t now)
{
    if (gSession == nullptr && allocationDue(now))
    {
        gSession = new (std::nothrow) Session();
        if (gSession != nullptr)
        {
            gSession->requests.begin();
            gSessionWord.set(gSession);
        }
        noteAllocation(gSession != nullptr, now);
    }
    return gSession != nullptr;
}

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
    src.identify = &gSession->setup.identify;
    src.identifyAction = gSession->setup.identifyAction;
    src.controlEvents = gSession->setup.controlEvents;
    src.cameraFunctionAtBoot = !cameraFunctionGated();
    src.lazyStartAtBoot = cameraLazyStart();
    gSession->page.gather(src, gRuntime->document(), gRuntime->pairs(), diag);
}

} // namespace

void setupStageBegin(ConfigRuntime &runtime, const SetupStageCut &cut)
{
    gRuntime = &runtime;
    gCut = cut;
}

void setupStageUpdate(uint32_t now, const ControlSample *sample)
{
    if (!haveSession(now))
    {
        return;
    }
    SetupSession &session = gSession->setup;

    const uint32_t leaseAt = gLeaseAt.get();
    if (leaseAt != gLeaseApplied)
    {
        gLeaseApplied = leaseAt;
        session.identify.refreshLease(leaseAt);
    }

    if (sample != nullptr)
    {
        gSession->page.noteSample(*sample, now);
        session.identify.update(*sample, now);
    }
    else
    {
        session.identify.tick(now);
    }

    if (!cameraPairing().busy())
    {
        setupLeave(SetupSubstate::Pairing);
    }

    SetupRequest &taken = gSession->taken;
    if (gSession->requests.receive(taken, 0))
    {
        gApplied = true;
        gRuntime->limitAux(gSession->page.snapshot().maxAux);
        if (gCut.filter != nullptr)
        {
            gCut.filter(taken, gRuntime->document().bridge);
        }
        gReply = applySetup(session, *gRuntime, taken, now);
        gReplied = true;
    }
}

bool setupStageDue(uint32_t now)
{
    return gSession != nullptr && !gHeld && gPublisher.due(now, gApplied);
}

const SetupSnapshot *setupStagePublish(uint32_t now, SnapshotSources &src, const Diagnostics &diag)
{
    gather(now, src, diag);
    const SetupSnapshot &doc = gSession->page.snapshot();
    uint32_t digest = 0;
    gDocLen = measureSnapshotJson(doc, gCut.sections, digest);
    gGeneration++;
    const bool force = gApplied;
    gApplied = false;
    return gDocLen != 0 && gPublisher.admit(now, digest, force) ? &doc : nullptr;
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
    Session *const s = gSessionWord.get();
    return s != nullptr && s->requests.send(r);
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

SetupDocument setupDocument()
{
    return {gDocLen, gPublisher.seq(), gGeneration,
            gAllocFailed.get() ? RouteError::NoMemory : RouteError::NotPublished};
}

uint16_t setupDocumentRead(uint32_t generation, uint16_t from, char *out, uint16_t cap)
{
    if (generation != gGeneration || gDocLen == 0)
    {
        return 0;
    }
    return snapshotJsonWindow(gSession->page.snapshot(), gCut.sections, from, out, cap);
}

void setupDocumentHold(bool held)
{
    gHeld = held;
}

bool setupStageFailed()
{
    return gAllocFailed.get();
}

void setupNoteControlEvent(ControlAction action, const ControlEvent &ev, uint32_t now)
{
    if (gSession == nullptr || ev.kind == ControlEventKind::None)
    {
        return;
    }
    ControlEventRecord &r = gSession->setup.controlEvents[(uint8_t)action];
    r.ev = ev;
    r.atMs = now;
    r.sent = false;
}

void setupNotePressSent(ControlAction action, const ControlEvent &ev)
{
    if (gSession == nullptr || ev.kind == ControlEventKind::None)
    {
        return;
    }
    gSession->setup.controlEvents[(uint8_t)action].sent = true;
}

bool setupControlsLive()
{
    return gSession != nullptr && cameraActiveRecord() != nullptr && !gSession->setup.identify.active();
}

void setupNoteIdentifyLease(uint32_t at)
{
    gLeaseAt.set(at);
}
