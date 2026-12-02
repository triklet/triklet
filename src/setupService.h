#pragma once

#include <stdint.h>

#include "DiagDerive.h"
#include "SetupStage.h"

// The standalone's host of the Setup stage. The server (platform/Wifi) runs on
// its own task: it copies the published document and posts requests and the
// Identify lease to the stage.

void setupServiceBegin();

// SETUP only: the restart an update or a Factory Reset asks for.
void setupServiceUpdate(uint32_t now);

// Last in the pass, after the conditions are derived.
void setupServicePublish(uint32_t now);

// Called once by platform/Wifi; the name is copied.
void setupNoteAp(const char *ssid, const char *ip);
void setupNoteApFailed();

// Failed when the AP did not start, or the document's buffer could not be had.
void setupDiagInputs(DiagInputs &in);
