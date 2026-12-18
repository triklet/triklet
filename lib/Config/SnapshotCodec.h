#pragma once

#include <stdint.h>

#include "BlobKeys.h"
#include "ConfigDocument.h"

static const uint32_t kPairMagic = 0x53504243u;
static const uint32_t kConfigMagic = 0x46434243u;

static const uint16_t kSnapshotHeaderBytes = 12;
static const uint16_t kSnapshotCrcBytes = 4;

struct SnapshotHeader
{
    uint32_t magic;
    uint16_t schema;
    uint32_t generation;
    uint16_t length;

    SnapshotHeader()
        : magic(0), schema(0), generation(0), length(0) {}
};

uint32_t snapshotCrc32(const uint8_t *data, uint16_t len);

class SnapshotCodec
{
public:
    static const uint16_t kPairRecordBytes = 3 + kCameraBondBytes;
    static const uint16_t kControlBytes = 11;
    static const uint16_t kCameraEntryBytes =
        2 + (kCameraNameChars + 1) + (kCameraOsdNameChars + 1);

    static const uint16_t kPairBytes =
        kSnapshotHeaderBytes + kCameraSlots * kPairRecordBytes + kSnapshotCrcBytes;
    static const uint16_t kConfigBytes =
        kSnapshotHeaderBytes +
        (2 + 3 * kControlBytes + 1 + (kSetupSsidChars + 1) + 2 + kCameraSlots * kCameraEntryBytes) +
        kSnapshotCrcBytes;

    static uint16_t encodePair(const PairSet &set, uint32_t generation,
                               uint8_t *buf, uint16_t cap);
    static uint16_t encodeConfig(const ConfigDocument &doc, uint32_t generation,
                                 uint8_t *buf, uint16_t cap);

    static bool peek(const uint8_t *buf, uint16_t len, uint32_t magic, SnapshotHeader &out);

    static bool decodePair(const uint8_t *buf, uint16_t len, PairSet &out);
    static bool decodeConfig(const uint8_t *buf, uint16_t len, ConfigDocument &out);
};

static_assert(SnapshotCodec::kPairBytes <= kBlobCapBytes, "the pairing snapshot outgrows the key store");
static_assert(SnapshotCodec::kConfigBytes <= kBlobCapBytes, "the configuration snapshot outgrows the key store");
