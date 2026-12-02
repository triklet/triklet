#pragma once

#include <stdint.h>

#include "OsdFormatter.h"
#include "SetupEntry.h"

// Called from bridgeEnterRun(); the entry window starts at `now`.
void setupEntryBegin(uint32_t now);

// Only devButton, BOOT_SETUP and StickGesture call this. False when the window
// has closed.
bool requestSetupEntry(SetupAuthority a, uint32_t now);

void setupEntryUpdate(uint32_t now);

// False until an entry has been accepted.
bool setupEntryRecord(EntryRecord &out);

// SetupEntry::gestureMayRun(), for the indicator.
bool setupEntryEligible();

// Gesture progress or a rejection, in place of the camera view.
bool setupEntryShow(uint32_t now, OsdElements &out);
