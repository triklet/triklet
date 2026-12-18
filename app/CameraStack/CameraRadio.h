#pragma once

#include <stdint.h>

#include "CameraDrivers.h"
#include "CameraScan.h"

void cameraRadioAddDrivers(CameraDrivers &into);

void cameraRadioBegin(int runLevel, int setupLevel);
bool cameraRadioStarted();

bool cameraRadioTakeAdvert(BleAdvert &out);
void cameraRadioPublishScan(const BleScan &want);

bool cameraRadioQuiet();

void cameraRadioRefuseStoreWrites(bool refuse);

bool cameraRadioStop(uint32_t boundMs);
