#include "SnapshotGather.h"

#include <string.h>

#include "TextCopy.h"

#include "ControlSet.h" // forward-declared in the header; read here

void SnapshotGatherer::noteSample(const ControlSample &s, uint32_t now)
{
    snap_.sample = s;
    snap_.haveSample = true;
    sampleAtMs_ = now;
}

const SetupSnapshot &SnapshotGatherer::gather(const SnapshotSources &src, const ConfigDocument &doc,
                                              const PairSet &pairs, const Diagnostics &conditions)
{
    SetupSnapshot &s = snap_;
    s.uptimeMs = src.now;
    s.mode = src.mode;
    s.substate = src.substate;

    s.fc = src.link.state;
    s.variant = src.link.variant;
    s.version = src.link.version;
    s.floors = src.link.floors;
    s.apiMajor = src.link.apiMajor;
    s.apiMinor = src.link.apiMinor;
    s.osdCapable = src.link.osdCapable;
    s.rcCurrent = src.link.rcCurrent;

    s.sampleAgeMs = s.haveSample ? src.now - sampleAtMs_ : 0;

    s.haveEntry = src.entry != nullptr;
    s.entry = s.haveEntry ? *src.entry : EntryRecord();

    s.bridge = doc.bridge;
    uint8_t paired = 0;
    for (const PairRecord &p : pairs.records)
    {
        if (p.used())
            paired++;
    }
    s.pairedCount = paired;
    s.bondCount = src.bonds;

    s.haveActive = src.active != nullptr && src.truth != nullptr;
    s.active = s.haveActive ? *src.active : CameraRecord();
    s.activePriority = s.haveActive ? src.activePriority : 0;
    s.truth = s.haveActive ? *src.truth : CameraTruth();
    s.activeLink = s.haveActive ? src.activeLink : CameraLinkState::Idle;
    s.activeLazy = s.haveActive ? src.activeLazy : CameraLazy::None;

    s.cameraRowCount = src.set != nullptr ? src.set->count() : 0;
    s.presenceCurrent = src.availabilityCurrent;
    for (uint8_t i = 0; i < kCameraSlots; i++)
    {
        const CameraRecord *r = i < s.cameraRowCount ? src.set->byPriority(i) : nullptr;
        s.cameraRows[i] = r != nullptr ? *r : CameraRecord();
        s.cameraPresence[i] = r != nullptr ? src.set->presence(*r) : CameraPresence::NotDetected;
    }

    const Discovery *d = src.discovery;
    s.scan = d != nullptr ? d->state() : DiscoveryState::Idle;
    s.scanElapsedMs = d != nullptr ? d->elapsedMs(src.now) : 0;
    s.scanTruncated = d != nullptr && d->truncated();
    s.candidateCount = d != nullptr ? d->count() : 0;
    for (uint8_t i = 0; i < Discovery::kCandidates; i++)
    {
        s.candidates[i] = i < s.candidateCount ? *d->at(i) : DiscoveryCandidate();
    }
    s.pairOutcome = src.pairing != nullptr ? src.pairing->outcome() : PairingOutcome::None;
    s.pairedSlot = src.pairing != nullptr ? src.pairing->pairedSlot() : 0;
    s.releasedSlot = src.pairing != nullptr ? src.pairing->releasedSlot() : 0;
    s.awaitingApproval = src.pairing != nullptr && src.pairing->awaitingApproval();

    const ChannelIdentify *ci = src.identify;
    s.identifyAction = src.identifyAction;
    s.identifyState = ci != nullptr ? ci->state() : ChannelIdentify::State::Idle;
    s.identifyRejection = ci != nullptr ? ci->rejection() : ChannelIdentify::Rejection::None;
    s.identifyAux = ci != nullptr ? ci->aux() : 0;
    s.identifyMoved = ci != nullptr ? ci->movedMask() : 0;
    s.identifyElapsedMs = ci != nullptr ? ci->elapsedMs(src.now) : 0;

    // The control monitor, one row per action. A row with no live control is
    // LEFT at its default rather than filled from the document: the monitor
    // shows the runtime evaluator's own reading or nothing, and a half-filled
    // row would be a separate approximation of runtime behaviour, which it must
    // never show.
    for (uint8_t a = 0; a < kControlActions; a++)
    {
        ControlMonitor &m = s.controls[a];
        m = ControlMonitor();

        if (src.controls != nullptr)
        {
            m.live = src.controls->reading((ControlAction)a, m.reading);
        }
        if (src.controlEvents != nullptr && src.controlEvents[a].have())
        {
            const ControlEventRecord &e = src.controlEvents[a];
            m.event = e.ev;
            m.eventAgeMs = src.now - e.atMs;
            m.pressSent = e.sent;
        }
    }

    s.osd = src.osd != nullptr ? *src.osd : OsdElements();
    s.fcBaud = src.fcBaud;
    s.apUp = src.apIp != nullptr;
    strncpy(s.ip, s.apUp ? src.apIp : "", sizeof s.ip - 1);
    s.ip[sizeof s.ip - 1] = 0;
    copyBounded(s.apSsid, s.apUp && src.apSsid != nullptr ? src.apSsid : "", kSetupSsidChars);

    s.target = src.target != nullptr ? src.target : "";
    s.firmware = src.firmware != nullptr ? src.firmware : "";
    s.update = src.update != nullptr ? *src.update : UpdateStatus();
    s.cameraFunctionAtBoot = src.cameraFunctionAtBoot;
    s.lazyStartAtBoot = src.lazyStartAtBoot;
    s.conditions = conditions;
    return s;
}
