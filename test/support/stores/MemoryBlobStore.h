#pragma once

#include "BlobKeys.h"
#include "BlobStore.h"
#include "SnapshotCodec.h"

// The suite's blob store: Config's blob functions answer from `blobs`, one per
// binary, which a suite resets in setUp().
//
// THIS VALIDATES NOTHING ABOUT Store. The faults model what a key-value
// backend can do to a caller -- a write that fails, a write interrupted part
// way, a read that fails, a read that returns other bytes -- so a native pass
// says the STORE survives them. It never says NVS produces exactly these and no
// others; that evidence is a device's to give.
class MemoryBlobStore
{
public:
    static const uint8_t kMaxKeys = 8;
    // The bound every record asserts its size against (BlobKeys.h), not the
    // largest of them today: the sizes are sums of field widths precisely so
    // they can move.
    static const uint16_t kBlobCap = kBlobCapBytes;

    MemoryBlobStore();

    BlobRead read(uint8_t key, uint8_t *buf, uint16_t &len);
    bool write(uint8_t key, const uint8_t *buf, uint16_t len);
    bool erase(uint8_t key);

    // Each fault arms ONE operation on ONE key and is spent by it, so a test
    // reads as "the power went at this write" rather than "this key is broken".
    void failNextWrite(uint8_t key);
    void tearNextWrite(uint8_t key, uint16_t keepBytes);
    void failNextRead(uint8_t key);
    void failNextErase(uint8_t key);
    void corruptNextRead(uint8_t key, uint16_t offset);

    // What the key actually holds, read around the faults. The tests that
    // matter assert a refused snapshot is still byte-for-byte present, which
    // a read the store itself makes could not establish.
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
        uint16_t arg; // TearWrite: bytes kept. CorruptRead: the offset flipped.

        Slot()
            : bytes(), len(0), fault(Fault::None), arg(0) {}
    };

    Slot slots[kMaxKeys];
};

extern MemoryBlobStore blobs;
