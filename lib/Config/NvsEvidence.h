#pragma once

#if defined(CB_MAINT_BENCH)

#include <stdint.h>

#include "BlobStore.h"
#include "ConfigDocument.h"

namespace NvsEvidence
{
enum : uint8_t
{
    kOk = 0,
    kSeedPairGen1 = 1,
    kSeedPairGen2 = 2,
    kSeedConfigGen1 = 3,
    kSeedConfigGen2 = 4,
    kPairNotOk = 5,
    kPairGeneration = 6,
    kPairContents = 7,
    kConfigNotOk = 8,
    kConfigGeneration = 9,
    kConfigContents = 10,
    kCorruptWrite = 11,
    kUnreachableWrite = 12,
};

static const uint8_t kSeededSlots = 2;
static const uint8_t kNewestSnapshot = 2;
static const uint8_t kNewestGeneration = 3;

PairSet pairFor(uint8_t snapshot);
ConfigDocument configFor(uint8_t snapshot);

uint8_t seed();

uint8_t verify(uint8_t *out, uint8_t cap);

uint8_t seedCorrupt();

ConfigDocument withUnreachableGeometry(const ConfigDocument &doc);
uint8_t seedUnreachable();

} // namespace NvsEvidence

#endif
