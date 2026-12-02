#pragma once

// The camera stack's radio: the one central, and a link for each driver this
// image carries. Loop task unless stated.

#include "CameraDrivers.h"
#include "CameraScan.h"

// Before cameraRadioBegin(): the registry gains every driver in the image.
void cameraRadioAddDrivers(CameraDrivers &into);

// Once, with the processor's power-level ordinals. Each driver posts to the
// worker from here on, if it started; cameraRadioStarted() is false before
// then and after a failed start.
void cameraRadioBegin(int runLevel, int setupLevel);
bool cameraRadioStarted();

bool cameraRadioTakeAdvert(BleAdvert &out);
// End of the pass: drops a dial the scan has overtaken, then publishes the want.
void cameraRadioPublishScan(const BleScan &want);

// Any task.
bool cameraRadioQuiet();
