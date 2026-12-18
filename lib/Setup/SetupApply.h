#pragma once

#include <stdint.h>

#include "ChannelIdentify.h"
#include "ConfigRuntime.h"
#include "SetupRequest.h"
#include "SetupSubstate.h"
#include "SnapshotGather.h"

struct SetupSession
{
    ChannelIdentify identify;
    ControlAction identifyAction = ControlAction::Record;

    ControlEventRecord controlEvents[kControlActions];
};

SetupReply applySetup(SetupSession &s, ConfigRuntime &rt, const SetupRequest &r, uint32_t now);

SetupRefusal setupStartDiscovery(uint32_t now);
void setupCloseDiscovery();
SetupRefusal setupPairCamera(const BleBond &bond, uint32_t now);
CommitResult setupRemoveCamera(uint8_t slot);
void setupCamerasSaved();

bool setupFactoryErase();
