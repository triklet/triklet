#pragma once

#include <stdint.h>

#include "ConfigDocument.h"
#include "Diagnostics.h"
#include "FcState.h"
#include "SetupSnapshot.h"

class ControlSet;

struct ControlEventRecord
{
    ControlEvent ev;
    uint32_t atMs;
    bool sent;

    ControlEventRecord()
        : ev(), atMs(0), sent(false) {}

    bool have() const { return ev.kind != ControlEventKind::None; }
};

struct SnapshotSources
{
    uint32_t now;
    BridgeMode mode;
    SetupSubstate substate;
    FcLinkFacts link;

    const EntryRecord *entry;

    const CameraRecord *active;
    uint8_t activePriority;
    const CameraTruth *truth;
    CameraLinkState activeLink;
    CameraLazy activeLazy;

    const CameraSet *set;
    bool availabilityCurrent;

    uint8_t bonds;

    const Discovery *discovery;
    const Pairing *pairing;

    const ChannelIdentify *identify;
    ControlAction identifyAction;

    const ControlSet *controls;
    const ControlEventRecord *controlEvents;

    const OsdElements *osd;

    uint32_t fcBaud;

    const char *apIp;
    const char *apSsid;

    const char *target;
    const char *firmware;

    const UpdateStatus *update;

    bool cameraFunctionAtBoot;
    bool lazyStartAtBoot;

    uint8_t maxAux;

    SnapshotSources()
        : now(0), mode(BridgeMode::Setup), substate(SetupSubstate::Idle), link(),
          entry(nullptr), active(nullptr), activePriority(0), truth(nullptr),
          activeLink(CameraLinkState::Idle), activeLazy(CameraLazy::None), set(nullptr), availabilityCurrent(true), bonds(0), discovery(nullptr),
          pairing(nullptr), identify(nullptr), identifyAction(ControlAction::Record),
          controls(nullptr), controlEvents(nullptr), osd(nullptr), fcBaud(0), apIp(nullptr), apSsid(nullptr), target(""), firmware(""), update(nullptr),
          cameraFunctionAtBoot(true), lazyStartAtBoot(false), maxAux(ControlSample::kMaxAux)
    {
    }
};

class SnapshotGatherer
{
public:
    SnapshotGatherer()
        : snap_(), sample_(), haveSample_(false), sampleAtMs_(0) {}

    void noteSample(const ControlSample &s, uint32_t now);

    const SetupSnapshot &gather(const SnapshotSources &src, const ConfigDocument &doc, const PairSet &pairs,
                                const Diagnostics &conditions);

    const SetupSnapshot &snapshot() const { return snap_; }

private:
    SetupSnapshot snap_;
    ControlSample sample_;
    bool haveSample_;
    uint32_t sampleAtMs_;
};
