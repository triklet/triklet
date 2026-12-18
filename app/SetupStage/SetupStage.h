#pragma once

#include <stdint.h>

#include "ControlSample.h"
#include "DiagDerive.h"
#include "SetupPage.h"
#include "SetupSnapshot.h"
#include "SnapshotGather.h"
#include "SnapshotJson.h"

class ConfigRuntime;

struct SetupStageCut
{
    uint16_t sections = SnapshotSection::All;
    void (*filter)(SetupRequest &request, const BridgeConfig &saved) = nullptr;
};

void setupStageBegin(ConfigRuntime &runtime, const SetupStageCut &cut = SetupStageCut());

void setupStageUpdate(uint32_t now, const ControlSample *sample);

bool setupStageDue(uint32_t now);

const SetupSnapshot *setupStagePublish(uint32_t now, SnapshotSources &src, const Diagnostics &diag);

void setupNoteControlEvent(ControlAction action, const ControlEvent &ev, uint32_t now);

void setupNotePressSent(ControlAction action, const ControlEvent &ev);

bool setupControlsLive();
