#pragma once

#include <stdint.h>

#include "ChannelIdentify.h"
#include "ConfigRuntime.h"
#include "SetupRequest.h"
#include "SetupSubstate.h"
#include "SnapshotGather.h"

// What exists only in SETUP; which operation holds it is SetupSubstate's.
struct SetupSession
{
    // One for all cards; starting it on another card restarts it.
    ChannelIdentify identify;
    ControlAction identifyAction = ControlAction::Record;

    // The last event per action, so one between publications is still shown.
    ControlEventRecord controlEvents[kControlActions];
};

// Routes a request to its owner. While an operation holds the session only
// closing the sheet is taken; everything else is refused Busy.
SetupReply applySetup(SetupSession &s, ConfigRuntime &rt, const SetupRequest &r, uint32_t now);

// Implemented by app/SetupStage, the factory erase by its host, and by the
// native suite.

// A held camera is released for a bind and restored if the bind fails.
SetupRefusal setupStartDiscovery(uint32_t now);
void setupCloseDiscovery();
// None means the bind now runs; any refusal means it never started.
SetupRefusal setupPairCamera(const BleBond &bond, uint32_t now);
CommitResult setupRemoveCamera(uint8_t slot);
// After a committed Save of names and order.
void setupCamerasSaved();

// Both stores erased; false when a step did not land.
bool setupFactoryErase();
