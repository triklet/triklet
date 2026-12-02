#pragma once

#include <stdint.h>

#include "BlobKeys.h"
#include "BlobStore.h"
#include "CameraDetails.h"
#include "CameraSet.h"
#include "RecordFrame.h"

// Cached connection details per slot, in one copy. A lost entry costs one
// discovery, so there is no read-back and no condition. An entry is used only
// for the camera it was learned from, so Remove needs no erase. Flash is
// written in SETUP only; RUN's learning is kept in RAM until then.
class DetailStore
{
public:
    // Layout in DetailStore.cpp.
    static const uint16_t kEntryBytes =
        kCameraBondBytes + 2 * CameraDetails::kHandles + 1 + CameraDetails::kVersionChars;
    static const uint16_t kBytes = kRecordHeadBytes + kCameraSlots * kEntryBytes + kRecordCrcBytes;

    DetailStore();

    void begin();

    // Writes anything pending, then each learned entry as it arrives.
    void enterSetup();

    bool stored(const CameraRecord &record, CameraDetails &out) const;
    void learned(uint8_t slot, const CameraDetails &details);

private:
    void write();

    CameraDetails table_[kCameraSlots]; // table_[slot-1]
    bool setup_;
    bool dirty_;
};

static_assert(DetailStore::kBytes <= kBlobCapBytes, "the connection details outgrow the key store");
