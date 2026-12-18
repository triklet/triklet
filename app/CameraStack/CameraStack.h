#pragma once

#include <stdint.h>

#include "CameraDriver.h"
#include "CameraLazy.h"
#include "CameraTruth.h"
#include "DiagDerive.h"
#include "Discovery.h"
#include "Pairing.h"
#include "SetupRequest.h"

class ConfigRuntime;

void cameraStackRadioBegin(int runLevel, int setupLevel);

void cameraStackRadioWhenNeeded(int runLevel, int setupLevel);

void cameraStackStoreWritesOnlyInSetup();

void cameraStackBegin(ConfigRuntime &runtime);

bool cameraStackReconcileBonds();

void cameraStackUpdate(uint32_t now, bool setup, bool quiet);
void cameraStackSettle(uint32_t now);

bool cameraStackStop(uint32_t boundMs);

bool cameraStackQuiet();

bool cameraFunctionGated();

bool cameraLazyStart();

const CameraTruth &cameraTruth();
const CameraRecord *cameraActiveRecord();
uint8_t cameraActivePriority();
CameraLinkState cameraActiveLink();
CameraLazy cameraActiveLazy();

SetupRefusal cameraStartDiscovery(uint32_t now);
void cameraCloseDiscovery();
SetupRefusal cameraPair(const BleBond &bond, uint32_t now);

CommitResult cameraRemove(uint8_t slot);
void cameraFollowConfig();

const CameraSet &cameraSet();
bool cameraAvailabilityCurrent();

void cameraDiagInputs(DiagInputs &in);

const Discovery &cameraDiscovery();
const Pairing &cameraPairing();

bool cameraRecordPress(uint32_t now);
void cameraModePress(uint16_t enabledModes, uint32_t now);
void cameraSwitchPress(uint32_t now);

void cameraRecordEdge(bool entering, uint32_t now);
bool cameraModeRegion(uint16_t enabledModes, CameraMode region, uint32_t now);
