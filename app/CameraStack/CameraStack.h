#pragma once

#include <stdint.h>

#include "CameraDriver.h"
#include "CameraLazy.h"
#include "CameraTruth.h"
#include "DiagDerive.h"
#include "Discovery.h"
#include "Pairing.h"
#include "SetupRequest.h"

// The camera objects and their pass; the per-pass sequence is CameraPump's.
// Loop task unless stated.

class ConfigRuntime;

// BOOT, before the configuration: reconciliation asks NimBLE for its bonds.
void cameraStackRadioBegin(int runLevel, int setupLevel);

// BOOT, after the configuration loads.
void cameraStackBegin(ConfigRuntime &runtime);

// setup: the bridge is in Setup. updating: an update holds the session.
void cameraStackUpdate(uint32_t now, bool setup, bool updating);
// After the controls and Setup, so the truth sees their selection.
void cameraStackSettle(uint32_t now);

// Any task. An update holds the session, the pass has published its quiet scan
// and the radio is idle; the upload waits on it.
bool cameraStackQuiet();

// Latched at boot. While true nothing scans, connects, pairs or is commanded.
bool cameraFunctionGated();

bool cameraLazyStart();

const CameraTruth &cameraTruth();
const CameraRecord *cameraActiveRecord(); // null while none is held
uint8_t cameraActivePriority();           // 1 highest; 0 with none held
// Separates "held but silent" from "gone", which the truth reports as one.
CameraLinkState cameraActiveLink();
CameraLazy cameraActiveLazy(); // None without the lazy start

// SETUP. A held camera is released for the bind, restored if it fails.
SetupRefusal cameraStartDiscovery(uint32_t now);
void cameraCloseDiscovery();
SetupRefusal cameraPair(const BleBond &bond, uint32_t now);

// SETUP. Removing the active camera drops its link first.
CommitResult cameraRemove(uint8_t slot);
void cameraFollowConfig();

const CameraSet &cameraSet();
// False while a bind or an update holds the radio, or the camera function is
// gated.
bool cameraAvailabilityCurrent();

void cameraDiagInputs(DiagInputs &in);

const Discovery &cameraDiscovery();
const Pairing &cameraPairing();

// A press the camera cannot take is dropped, never queued.
bool cameraRecordPress(uint32_t now);
void cameraModePress(uint16_t enabledModes, uint32_t now);
void cameraSwitchPress(uint32_t now);

// The Record Switch never reads recording state; the Mode Selector reads no
// camera state.
void cameraRecordEdge(bool entering, uint32_t now);
bool cameraModeRegion(uint16_t enabledModes, CameraMode region, uint32_t now);
