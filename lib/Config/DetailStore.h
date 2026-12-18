#pragma once

#include <stdint.h>

#include "BlobKeys.h"
#include "BlobStore.h"
#include "CameraDetails.h"
#include "CameraSet.h"
#include "RecordFrame.h"

class DetailStore
{
public:
    static const uint16_t kEntryBytes =
        kCameraBondBytes + 2 * CameraDetails::kHandles + 1 + CameraDetails::kVersionChars;
    static const uint16_t kBytes = kRecordHeadBytes + kCameraSlots * kEntryBytes + kRecordCrcBytes;

    DetailStore();

    void begin();

    void enterSetup();

    bool stored(const CameraRecord &record, CameraDetails &out) const;
    void learned(uint8_t slot, const CameraDetails &details);

private:
    void write();

    CameraDetails table_[kCameraSlots];
    bool setup_;
    bool dirty_;
};

static_assert(DetailStore::kBytes <= kBlobCapBytes, "the connection details outgrow the key store");
