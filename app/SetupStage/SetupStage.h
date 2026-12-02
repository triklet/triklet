#pragma once

#include <stdint.h>

#include "ControlSample.h"
#include "DiagDerive.h"
#include "SetupPage.h"
#include "SetupSnapshot.h"
#include "SnapshotGather.h"

// The Setup session and its page's document: the operation holder, the request
// slot, the gatherer and the publisher. Loop task. What the host's page calls
// is in SetupPage.h.

class ConfigRuntime;

void setupStageBegin(ConfigRuntime &runtime);

// Every Setup pass; `sample` is null on a pass without one. The first call
// enters Setup for the boot: control notes made before it are dropped.
void setupStageUpdate(uint32_t now, const ControlSample *sample);

// Last in the pass: whether a document is gathered this pass, 5 Hz and at once
// after a request so a Save shows at once. True records the gather.
bool setupStageDue(uint32_t now);

// Only when due. `src` holds the host's facts and the stage adds its own. The
// document when it was admitted, else null.
const SetupSnapshot *setupStagePublish(uint32_t now, SnapshotSources &src, const Diagnostics &diag);

// Kept so a press between two publications still shows; dropped outside Setup.
void setupNoteControlEvent(ControlAction action, const ControlEvent &ev, uint32_t now);

// Called after the routing gate in the same step, so both describe one event.
void setupNotePressSent(ControlAction action, const ControlEvent &ev);

// Setup with an active camera and no Identify running.
bool setupControlsLive();
