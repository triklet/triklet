#include "MemoryBlobStore.h"

#include <string.h>

MemoryBlobStore blobs;

BlobRead blobRead(uint8_t key, uint8_t *buf, uint16_t &len)
{
    return blobs.read(key, buf, len);
}

bool blobWrite(uint8_t key, const uint8_t *buf, uint16_t len)
{
    return blobs.write(key, buf, len);
}

bool blobErase(uint8_t key)
{
    return blobs.erase(key);
}

MemoryBlobStore::MemoryBlobStore()
    : slots() {}

BlobRead MemoryBlobStore::read(uint8_t key, uint8_t *buf, uint16_t &len)
{
    if (key >= kMaxKeys || buf == nullptr)
    {
        return BlobRead::Failed;
    }
    Slot &s = slots[key];
    s.reads++;

    if (s.fault == Fault::FailRead)
    {
        if (--s.arg == 0)
        {
            s.fault = Fault::None;
        }
        return BlobRead::Failed;
    }
    if (s.len == 0)
    {
        return BlobRead::Absent;
    }
    if (s.len > len)
    {
        return BlobRead::Failed;
    }

    memcpy(buf, s.bytes, s.len);
    len = s.len;

    if (s.fault == Fault::CorruptRead)
    {
        s.fault = Fault::None;
        if (s.arg < s.len)
        {
            buf[s.arg] = (uint8_t)(buf[s.arg] ^ 0xFF);
        }
    }
    return BlobRead::Ok;
}

bool MemoryBlobStore::write(uint8_t key, const uint8_t *buf, uint16_t len)
{
    if (key >= kMaxKeys || buf == nullptr || len > kBlobCap)
    {
        return false;
    }
    Slot &s = slots[key];

    if (s.fault == Fault::FailWrite)
    {
        s.fault = Fault::None;
        return false;
    }
    if (s.fault == Fault::TearWrite)
    {
        s.fault = Fault::None;
        const uint16_t kept = (s.arg < len) ? s.arg : len;
        memcpy(s.bytes, buf, kept);
        s.len = kept;
        return true;
    }

    memcpy(s.bytes, buf, len);
    s.len = len;
    return true;
}

void MemoryBlobStore::failNextWrite(uint8_t key)
{
    if (key < kMaxKeys)
        slots[key].fault = Fault::FailWrite;
}

void MemoryBlobStore::tearNextWrite(uint8_t key, uint16_t keepBytes)
{
    if (key < kMaxKeys)
    {
        slots[key].fault = Fault::TearWrite;
        slots[key].arg = keepBytes;
    }
}

bool MemoryBlobStore::erase(uint8_t key)
{
    if (key >= kMaxKeys)
    {
        return false;
    }
    Slot &s = slots[key];
    if (s.fault == Fault::FailErase)
    {
        s.fault = Fault::None;
        return false;
    }
    s.len = 0;
    return true;
}

void MemoryBlobStore::failNextErase(uint8_t key)
{
    if (key < kMaxKeys)
    {
        slots[key].fault = Fault::FailErase;
    }
}

void MemoryBlobStore::failNextRead(uint8_t key, uint16_t times)
{
    if (key < kMaxKeys && times != 0)
    {
        slots[key].fault = Fault::FailRead;
        slots[key].arg = times;
    }
}

void MemoryBlobStore::failBootLoad(uint8_t keyA, uint8_t keyB)
{
    failNextRead(keyA, 2);
    failNextRead(keyB, 2);
}

void MemoryBlobStore::corruptNextRead(uint8_t key, uint16_t offset)
{
    if (key < kMaxKeys)
    {
        slots[key].fault = Fault::CorruptRead;
        slots[key].arg = offset;
    }
}

uint16_t MemoryBlobStore::rawLength(uint8_t key) const
{
    return (key < kMaxKeys) ? slots[key].len : 0;
}

const uint8_t *MemoryBlobStore::raw(uint8_t key) const
{
    return (key < kMaxKeys) ? slots[key].bytes : nullptr;
}

uint16_t MemoryBlobStore::reads(uint8_t key) const
{
    return (key < kMaxKeys) ? slots[key].reads : 0;
}
