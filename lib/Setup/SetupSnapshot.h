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

struct ControlMonitor
{
    bool live;
    ControlReading reading;

    ControlEvent event;
    uint32_t eventAgeMs;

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

    bool haveSample;
    ControlSample sample;
    uint32_t sampleAgeMs;
    bool rcCurrent;

    ControlMonitor controls[kControlActions];

    bool haveEntry;
    EntryRecord entry;

    BridgeConfig bridge;
    uint8_t pairedCount;
    uint8_t bondCount;

    bool haveActive;
    CameraRecord active;
    uint8_t activePriority;
    CameraTruth truth;
    CameraLinkState activeLink;
    CameraLazy activeLazy;

    CameraRecord cameraRows[kCameraSlots];
    CameraPresence cameraPresence[kCameraSlots];
    uint8_t cameraRowCount;
    bool presenceCurrent;

    DiscoveryState scan;
    uint32_t scanElapsedMs;
    bool scanTruncated;
    uint8_t candidateCount;
    DiscoveryCandidate candidates[Discovery::kCandidates];
    PairingOutcome pairOutcome;
    uint8_t pairedSlot;
    uint8_t releasedSlot;
    bool awaitingApproval;

    ControlAction identifyAction;
    ChannelIdentify::State identifyState;
    ChannelIdentify::Rejection identifyRejection;
    uint8_t identifyAux;
    uint32_t identifyMoved;
    uint32_t identifyElapsedMs;

    OsdElements osd;

    uint32_t fcBaud;

    bool apUp;
    char ip[16];
    char apSsid[kSetupSsidChars + 1];

    const char *target;
    const char *firmware;

    UpdateStatus update;

    bool cameraFunctionAtBoot;
    bool lazyStartAtBoot;

    uint8_t maxAux;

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
          maxAux(ControlSample::kMaxAux), conditions()
    {
    }
};
