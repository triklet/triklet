#pragma once

#if defined(CB_MAINT_BENCH)

#include <stdint.h>

#include "BlobStore.h"
#include "ConfigDocument.h"

// Bench-only seeds and checks that drive the real NVS store through commit()
// and load(), to show a generation survives a power cycle.
namespace NvsEvidence
{

// One-byte outcome, so the 16-byte maintenance payload never carries a
// document.
enum : uint8_t
{
    kOk = 0,
    kSeedPairGen1 = 1,
    kSeedPairGen2 = 2,
    kSeedConfigGen1 = 3,
    kSeedConfigGen2 = 4,
    kPairNotOk = 5,      // load was not Ok: a snapshot is missing or refused
    kPairGeneration = 6, // the newest generation was not the second one
    kPairContents = 7,
    kConfigNotOk = 8,
    kConfigGeneration = 9,
    kConfigContents = 10,
    kCorruptWrite = 11,     // a damaged snapshot could not be written
    kUnreachableWrite = 12, // the document was refused, or its write failed
};

static const uint8_t kSeededSlots = 2;
// The first commit to an empty store fills both keys, so snapshot 1 lands as
// generations 1 and 2 and snapshot 2 as generation 3.
static const uint8_t kNewestSnapshot = 2;
static const uint8_t kNewestGeneration = 3;

// Shared by the seed and the comparison.
PairSet pairFor(uint8_t snapshot);
ConfigDocument configFor(uint8_t snapshot);

// Commits snapshot 1 then 2 to both documents. Returns kOk or the failing step.
uint8_t seed();

// Fills `out` with [pass, reason, pair generation, config generation]; returns
// 4, or 0 when `cap` is too small.
uint8_t verify(uint8_t *out, uint8_t cap);

// Every snapshot present with one byte changed, failing its CRC, so the next
// load is Reset rather than Blank.
uint8_t seedCorrupt();

// Controls with geometry no value on the 900-2100 us axis reaches, written
// through load's gate because commit's refuses it. Unassigned controls are
// assigned.
ConfigDocument withUnreachableGeometry(const ConfigDocument &doc);
uint8_t seedUnreachable();

} // namespace NvsEvidence

#endif // CB_MAINT_BENCH
