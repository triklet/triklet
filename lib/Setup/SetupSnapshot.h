#pragma once

#include <stdint.h>
#include <string.h>

#include "BridgeMode.h"
#include "CameraLazy.h"
#include "CameraTruth.h"
#include "ChannelIdentify.h"
#include "Pairing.h"
#include "ConfigDocument.h"
#include "ControlEvaluator.h"
#include "ControlSample.h"
#include "Diagnostics.h"
#include "FcState.h"
#include "OsdFormatter.h"
#include "SetupEntry.h"
#include "SetupSubstate.h"
#include "UpdateTransaction.h"

// The snapshot the loop task publishes for the Setup page. Server handlers
// serialise this and read no state machine, since the machines run on the loop
// task. Filled by SnapshotGatherer; nothing here is derived.

// One control as the Setup monitor shows it.
struct ControlMonitor
{
    // False when unassigned or of a kind the action does not take; the rest of
    // the row then means nothing.
    bool live;
    ControlReading reading;

    // The last event (None if none yet) and its age; how long it stays on
    // screen is the page's choice.
    ControlEvent event;
    uint32_t eventAgeMs;

    // The event was routed to the camera, not only observed.
    bool pressSent;

    ControlMonitor()
        : live(false), reading(), event(), eventAgeMs(0), pressSent(false) {}

    bool haveEvent() const { return event.kind != ControlEventKind::None; }
};

struct SetupSnapshot
{
    uint32_t uptimeMs;

    BridgeMode mode;
    SetupSubstate substate;

    FcState fc;
    FcVariant variant;
    FcVersion version;
    FcVersionFloors floors;
    uint8_t apiMajor;
    uint8_t apiMinor;
    bool osdCapable;

    // The latest sample, its age, and whether RC data is current.
    bool haveSample;
    ControlSample sample;
    uint32_t sampleAgeMs;
    bool rcCurrent;

    // Indexed by ControlAction.
    ControlMonitor controls[kControlActions];

    bool haveEntry;
    EntryRecord entry;

    BridgeConfig bridge; // as stored
    uint8_t pairedCount;
    uint8_t bondCount; // bonds the key store holds

    bool haveActive;
    CameraRecord active;
    uint8_t activePriority; // 1 highest
    CameraTruth truth;
    // The radio's state, which the truth collapses into OFFLINE. Never
    // suspended, unlike presence.
    CameraLinkState activeLink;
    CameraLazy activeLazy;

    // Paired cameras in priority order (the bond is never serialised).
    // presenceCurrent is false while a bind holds the radio.
    CameraRecord cameraRows[kCameraSlots];
    CameraPresence cameraPresence[kCameraSlots];
    uint8_t cameraRowCount;
    bool presenceCurrent;

    // The Pair sheet; a running bind is the substate Pairing.
    DiscoveryState scan;
    uint32_t scanElapsedMs;
    bool scanTruncated;
    uint8_t candidateCount;
    DiscoveryCandidate candidates[Discovery::kCandidates];
    PairingOutcome pairOutcome;
    uint8_t pairedSlot;
    uint8_t releasedSlot; // the camera disconnected for the bind, or 0
    // The camera is asking its owner to approve on its own screen.
    bool awaitingApproval;

    // Identify Channel; Idle means none is open.
    ControlAction identifyAction;
    ChannelIdentify::State identifyState;
    ChannelIdentify::Rejection identifyRejection;
    uint8_t identifyAux;    // 1 = AUX1, 0 until identified
    uint32_t identifyMoved; // bit n-1 = AUX n was exercised
    uint32_t identifyElapsedMs;

    // The two OSD strings as composed.
    OsdElements osd;

    // The bridge's MSP rate; 0 where none.
    uint32_t fcBaud;

    // The network as raised; bridge.setupSsid is the stored name.
    bool apUp;
    char ip[16];
    char apSsid[kSetupSsidChars + 1];

    const char *target;   // static string
    const char *firmware; // static string

    UpdateStatus update;

    // What this boot runs with; bridge.* is what the next start will.
    bool cameraFunctionAtBoot;
    bool lazyStartAtBoot;

    Diagnostics conditions;

    SetupSnapshot()
        : uptimeMs(0), mode(BridgeMode::Boot), substate(SetupSubstate::Idle),
          fc(FcState::Identifying), variant(FcVariant::Unknown), version(), floors(), apiMajor(0), apiMinor(0),
          osdCapable(false), haveSample(false), sample(), sampleAgeMs(0), rcCurrent(false),
          haveEntry(false), entry(), bridge(), pairedCount(0), bondCount(0), haveActive(false), active(),
          activePriority(0), truth(), activeLink(CameraLinkState::Idle), activeLazy(CameraLazy::None),
          cameraRows(),
          cameraPresence(), cameraRowCount(0),
          presenceCurrent(true), scan(DiscoveryState::Idle), scanElapsedMs(0),
          scanTruncated(false), candidateCount(0), candidates(),
          pairOutcome(PairingOutcome::None), pairedSlot(0), releasedSlot(0), awaitingApproval(false),
          identifyAction(ControlAction::Record), identifyState(ChannelIdentify::State::Idle),
          identifyRejection(ChannelIdentify::Rejection::None), identifyAux(0), identifyMoved(0),
          identifyElapsedMs(0),
          osd(), fcBaud(0), apUp(false), ip(), apSsid(), target(""), firmware(""), update(), cameraFunctionAtBoot(true), lazyStartAtBoot(false),
          conditions()
    {
    }
};
