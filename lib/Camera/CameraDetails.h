#pragma once

#include <stdint.h>
#include <string.h>

#include "CameraBond.h"

// Attribute handles learned from one camera, kept so the next connection skips
// discovery. They hold as long as the camera's firmware does, so its version
// string is checked before they are trusted. The meaning of each handle is the
// driver's alone.
struct CameraDetails
{
    static const uint8_t kHandles = 7;
    static const uint8_t kVersionChars = 24;

    BleBond of; // the camera they were learned from
    uint16_t handle[kHandles];
    uint8_t verLen;          // 0: nothing learned
    char ver[kVersionChars]; // not terminated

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

// Implemented by Config's DetailStore. Loop task only.

// True only for details learned from the camera this record names.
bool cameraStoredDetails(const CameraRecord &record, CameraDetails &out);

// Details with no version are not kept.
void cameraLearnedDetails(uint8_t slot, const CameraDetails &details);

// Setup entry: details learned in RUN are written now, and each one learned
// from here on as it arrives.
void cameraDetailsEnterSetup();
