#pragma once

#include "BlobKeys.h"
#include "BlobStore.h"
#include "SnapshotCodec.h"

class MemoryBlobStore
{
public:
    static const uint8_t kMaxKeys = 8;
    static const uint16_t kBlobCap = kBlobCapBytes;

    MemoryBlobStore();

    BlobRead read(uint8_t key, uint8_t *buf, uint16_t &len);
    bool write(uint8_t key, const uint8_t *buf, uint16_t len);
    bool erase(uint8_t key);

    void failNextWrite(uint8_t key);
    void tearNextWrite(uint8_t key, uint16_t keepBytes);
    void failNextRead(uint8_t key);
    void failNextErase(uint8_t key);
    void corruptNextRead(uint8_t key, uint16_t offset);

    uint16_t rawLength(uint8_t key) const;
    const uint8_t *raw(uint8_t key) const;

private:
    enum class Fault : uint8_t
    {
        None,
        FailWrite,
        TearWrite,
        FailRead,
        FailErase,
        CorruptRead,
    };

    struct Slot
    {
        uint8_t bytes[kBlobCap];
        uint16_t len;
        Fault fault;
        uint16_t arg;

        Slot()
            : bytes(), len(0), fault(Fault::None), arg(0) {}
    };

    Slot slots[kMaxKeys];
};

extern MemoryBlobStore blobs;
