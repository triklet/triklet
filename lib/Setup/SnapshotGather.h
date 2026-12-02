#pragma once

#include <stdint.h>

#include "ConfigDocument.h"
#include "Diagnostics.h"
#include "FcState.h"
#include "SetupSnapshot.h"

// The snapshot's only gatherer, shared by setupService and the SITL harness.
class ControlSet;

// A control's last event, kept by the session since ControlSet keeps none.
struct ControlEventRecord
{
    ControlEvent ev;
    uint32_t atMs;
    // Routed to the camera, or only observed.
    bool sent;

    ControlEventRecord()
        : ev(), atMs(0), sent(false) {}

    bool have() const { return ev.kind != ControlEventKind::None; }
};

// Plain inputs, so the gatherer reads no service and runs natively.
// A null pointer is a source this image lacks.
struct SnapshotSources
{
    uint32_t now;
    BridgeMode mode;
    SetupSubstate substate;
    FcLinkFacts link;

    // Null until an entry has been accepted.
    const EntryRecord *entry;

    // Null while none is held; the rest is read only with a camera.
    const CameraRecord *active;
    uint8_t activePriority;
    const CameraTruth *truth;
    CameraLinkState activeLink;
    CameraLazy activeLazy;

    // availabilityCurrent is false while a bind or an update holds the radio
    // and while the camera function is off.
    const CameraSet *set;
    bool availabilityCurrent;

    // Bonds the key store holds.
    uint8_t bonds;

    const Discovery *discovery;
    const Pairing *pairing;

    // Null reads as Idle.
    const ChannelIdentify *identify;
    ControlAction identifyAction;

    // Null: every row reads as no live control.
    const ControlSet *controls;
    const ControlEventRecord *controlEvents; // kControlActions of them

    // Null: the preview is empty.
    const OsdElements *osd;

    // 0 where there is no UART to name.
    uint32_t fcBaud;

    // apIp is null while the AP is down.
    const char *apIp;
    const char *apSsid;

    const char *target;   // static string
    const char *firmware; // static string

    const UpdateStatus *update;

    // As this boot latched them; the document's take effect next start.
    bool cameraFunctionAtBoot;
    bool lazyStartAtBoot;

    SnapshotSources()
        : now(0), mode(BridgeMode::Setup), substate(SetupSubstate::Idle), link(),
          entry(nullptr), active(nullptr), activePriority(0), truth(nullptr),
          activeLink(CameraLinkState::Idle), activeLazy(CameraLazy::None), set(nullptr), availabilityCurrent(true), bonds(0), discovery(nullptr),
          pairing(nullptr), identify(nullptr), identifyAction(ControlAction::Record),
          controls(nullptr), controlEvents(nullptr), osd(nullptr), fcBaud(0), apIp(nullptr), apSsid(nullptr), target(""), firmware(""), update(nullptr),
          cameraFunctionAtBoot(true), lazyStartAtBoot(false)
    {
    }
};

class SnapshotGatherer
{
public:
    SnapshotGatherer()
        : snap_(), sampleAtMs_(0) {}

    // Every sample the pass takes, so one between gathers is not missed.
    void noteSample(const ControlSample &s, uint32_t now);

    const SetupSnapshot &gather(const SnapshotSources &src, const ConfigDocument &doc, const PairSet &pairs,
                                const Diagnostics &conditions);

    const SetupSnapshot &snapshot() const { return snap_; }

private:
    SetupSnapshot snap_;
    uint32_t sampleAtMs_;
};
