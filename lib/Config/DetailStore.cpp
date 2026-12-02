#include "DetailStore.h"

#include <string.h>

namespace
{

//   [ head ][ kCameraSlots entries ][ crc32 ]                (RecordFrame.h)
//   entry: [ bond kCameraBondBytes ][ handles u16 each ][ verLen 1 ][ ver ]
// An entry with verLen 0 is empty.
const uint32_t kMagic = 0x54444243u; // 'C','B','D','T'
const uint16_t kSchema = 1;

const uint16_t kEntryBytes = DetailStore::kEntryBytes;
const uint16_t kBytes = DetailStore::kBytes;

bool slotOk(uint8_t slot)
{
    return slot >= 1 && slot <= kCameraSlots;
}

void encodeEntry(const CameraDetails &d, uint8_t *at)
{
    at += d.of.pack(at);
    for (uint8_t h = 0; h < CameraDetails::kHandles; h++, at += 2)
    {
        lePut(at, d.handle[h], 2);
    }
    *at++ = d.verLen;
    memcpy(at, d.ver, CameraDetails::kVersionChars);
}

void decodeEntry(const uint8_t *at, CameraDetails &d)
{
    (void)BleBond::unpack(at, kCameraBondBytes, d.of);
    at += kCameraBondBytes;
    for (uint8_t h = 0; h < CameraDetails::kHandles; h++, at += 2)
    {
        d.handle[h] = (uint16_t)leGet(at, 2);
    }
    d.verLen = *at++;
    memcpy(d.ver, at, CameraDetails::kVersionChars);
    if (!d.known())
    {
        d = CameraDetails();
    }
}

} // namespace

const uint16_t DetailStore::kEntryBytes;
const uint16_t DetailStore::kBytes;

DetailStore::DetailStore()
    : table_(), setup_(false), dirty_(false) {}

void DetailStore::begin()
{
    uint8_t buf[kBytes];
    uint16_t len = sizeof buf;
    if (blobRead(kDetailsKey, buf, len) != BlobRead::Ok || !recordIntact(buf, len, kBytes, kMagic, kSchema))
    {
        return;
    }
    for (uint8_t i = 0; i < kCameraSlots; i++)
    {
        decodeEntry(buf + kRecordHeadBytes + i * kEntryBytes, table_[i]);
    }
}

void DetailStore::enterSetup()
{
    setup_ = true;
    if (dirty_)
    {
        write();
    }
}

bool DetailStore::stored(const CameraRecord &record, CameraDetails &out) const
{
    BleBond b;
    if (!slotOk(record.slot) || !BleBond::unpack(record, b))
    {
        return false;
    }
    const CameraDetails &d = table_[record.slot - 1];
    if (!d.known() || !(d.of == b))
    {
        return false;
    }
    out = d;
    return true;
}

void DetailStore::learned(uint8_t slot, const CameraDetails &details)
{
    if (!slotOk(slot) || !details.known() || table_[slot - 1] == details)
    {
        return;
    }
    table_[slot - 1] = details;
    dirty_ = true;
    if (setup_)
    {
        write();
    }
}

// One attempt, never retried: the table in hand serves this power-up and the
// next one discovers.
void DetailStore::write()
{
    uint8_t buf[kBytes];
    for (uint8_t i = 0; i < kCameraSlots; i++)
    {
        encodeEntry(table_[i], buf + kRecordHeadBytes + i * kEntryBytes);
    }
    recordSeal(buf, kBytes, kMagic, kSchema);
    (void)blobWrite(kDetailsKey, buf, kBytes);
    dirty_ = false;
}
