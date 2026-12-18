#pragma once

#include <stdint.h>

#include "CameraModel.h"

static const uint8_t kCameraBondBytes = 7;

static const uint8_t kCameraOsdNameChars = 4;
static const uint8_t kCameraNameChars = 20;

struct CameraRecord
{
    uint8_t slot;
    CameraModel model;
    char cameraName[kCameraNameChars + 1];
    char osdName[kCameraOsdNameChars + 1];
    uint8_t bond[kCameraBondBytes];
    uint8_t bondLen;

    CameraRecord()
        : slot(0), model(CameraModel::Unknown),
          cameraName(), osdName(), bond(), bondLen(0) {}

    bool used() const { return slot != 0; }
};
