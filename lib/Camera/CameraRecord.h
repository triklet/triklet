#pragma once

#include <stdint.h>

#include "CameraModel.h"

// A BLE address and its type, opaque to the set; BleBond is the one layout that
// reads them.
static const uint8_t kCameraBondBytes = 7;

// The camera name's bound is in UTF-8 bytes, not characters.
static const uint8_t kCameraOsdNameChars = 4;
static const uint8_t kCameraNameChars = 20;

// Created only by pairing, removed only explicitly. Bond material never leaves
// the device.
struct CameraRecord
{
    uint8_t slot; // 1..8 the pairing slot, stable until removed; 0 free
    CameraModel model;
    char cameraName[kCameraNameChars + 1];
    char osdName[kCameraOsdNameChars + 1];
    uint8_t bond[kCameraBondBytes]; // a BleBond; opaque to the set
    uint8_t bondLen;

    CameraRecord()
        : slot(0), model(CameraModel::Unknown),
          cameraName(), osdName(), bond(), bondLen(0) {}

    bool used() const { return slot != 0; }
};
