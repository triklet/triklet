#pragma once

#include <stdint.h>

#include "DiagDerive.h"
#include "SetupStage.h"

void setupServiceBegin();

void setupServiceUpdate(uint32_t now);

void setupServicePublish(uint32_t now);

void setupNoteAp(const char *ssid, const char *ip);
void setupNoteApFailed();

void setupDiagInputs(DiagInputs &in);
