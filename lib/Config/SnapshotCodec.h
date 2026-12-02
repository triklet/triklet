#pragma once

#include <stdint.h>

#include "BlobKeys.h"
#include "ConfigDocument.h"

// The one snapshot format, used for both documents:
//
//   [ magic u32 ][ schema u16 ][ generation u32 ][ length u16 ][ payload ][ crc32 u32 ]
//
// Little-endian, byte by byte, so struct padding never enters the format.

static const uint32_t kPairMagic = 0x53504243u;   // 'C','B','P','S'
static const uint32_t kConfigMagic = 0x46434243u; // 'C','B','C','F'

static const uint16_t kSnapshotHeaderBytes = 12;
static const uint16_t kSnapshotCrcBytes = 4;

// `length` is the payload alone, so a truncated blob is caught on arithmetic.
struct SnapshotHeader
{
    uint32_t magic;
    uint16_t schema;
    uint32_t generation;
    uint16_t length;

    SnapshotHeader()
        : magic(0), schema(0), generation(0), length(0) {}
};

// CRC-32/ISO-HDLC (reflected 0xEDB88320), bitwise to avoid a 1 KiB table.
uint32_t snapshotCrc32(const uint8_t *data, uint16_t len);

class SnapshotCodec
{
public:
    // Summed from the field widths, so they track the bond, name and slot
    // sizes.
    static const uint16_t kPairRecordBytes = 3 + kCameraBondBytes; // slot, model, bondLen, bond
    static const uint16_t kControlBytes = 11;                      // kind, aux, range x2, boundary, cycleLow, boundary2
    static const uint16_t kCameraEntryBytes =
        2 + (kCameraNameChars + 1) + (kCameraOsdNameChars + 1); // slot, names, rank

    static const uint16_t kPairBytes =
        kSnapshotHeaderBytes + kCameraSlots * kPairRecordBytes + kSnapshotCrcBytes;
    static const uint16_t kConfigBytes =
        kSnapshotHeaderBytes +
        (2 + 3 * kControlBytes + 1 + (kSetupSsidChars + 1) + 2 + kCameraSlots * kCameraEntryBytes) +
        kSnapshotCrcBytes;

    // Bytes written, or 0 when cap is too small. Never partially writes.
    static uint16_t encodePair(const PairSet &set, uint32_t generation,
                               uint8_t *buf, uint16_t cap);
    static uint16_t encodeConfig(const ConfigDocument &doc, uint32_t generation,
                                 uint8_t *buf, uint16_t cap);

    // Structure, CRC, then header. True if intact and carrying `magic`; the
    // caller rules on the schema.
    static bool peek(const uint8_t *buf, uint16_t len, uint32_t magic, SnapshotHeader &out);

    // This image's schema only; anything peek() rejects is refused too.
    static bool decodePair(const uint8_t *buf, uint16_t len, PairSet &out);
    static bool decodeConfig(const uint8_t *buf, uint16_t len, ConfigDocument &out);
};

static_assert(SnapshotCodec::kPairBytes <= kBlobCapBytes, "the pairing snapshot outgrows the key store");
static_assert(SnapshotCodec::kConfigBytes <= kBlobCapBytes, "the configuration snapshot outgrows the key store");
