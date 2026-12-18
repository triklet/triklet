#pragma once

#include <stdint.h>
#include <string.h>

#include "CameraBond.h"

struct CameraDetails
{
    static const uint8_t kHandles = 7;
    static const uint8_t kVersionChars = 24;

    BleBond of;
    uint16_t handle[kHandles];
    uint8_t verLen;
    char ver[kVersionChars];

    CameraDetails()
        : of(), handle(), verLen(0), ver() {}

    bool known() const { return verLen != 0 && verLen <= kVersionChars; }

    bool sameVersion(const char *v, uint8_t n) const
    {
        return n != 0 && n == verLen && memcmp(v, ver, n) == 0;
    }

    bool operator==(const CameraDetails &o) const
    {
        return of == o.of && memcmp(handle, o.handle, sizeof handle) == 0 && sameVersion(o.ver, o.verLen);
    }
};

bool cameraStoredDetails(const CameraRecord &record, CameraDetails &out);

void cameraLearnedDetails(uint8_t slot, const CameraDetails &details);

void cameraDetailsEnterSetup();
