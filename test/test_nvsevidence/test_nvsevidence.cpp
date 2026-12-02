// The device evidence for the two-snapshot store (two independent snapshots,
// the newest valid wins; write, read back, verify, then switch), proven on
// MEMORY first. What runs on the bench is this same code over Store, so a
// failure there is the NVS backend and not the seed or the comparison --
// which is the whole reason this suite exists ahead of the session.
//
// NOTHING HERE VALIDATES Store.

#include <string.h>
#include <unity.h>

#include "ConfigGates.h"
#include "MemoryBlobStore.h"
#include "NvsEvidence.h"
#include "SnapshotCodec.h"
#include "SnapshotStore.h"

void setUp()
{
    blobs = MemoryBlobStore();
}
void tearDown() {}

namespace
{

// The four bytes verify() answers with.
struct Answer
{
    uint8_t pass;
    uint8_t reason;
    uint8_t pairGeneration;
    uint8_t configGeneration;
};

Answer verifyOn()
{
    uint8_t out[8] = {0};
    const uint8_t n = NvsEvidence::verify(out, (uint8_t)sizeof out);
    TEST_ASSERT_EQUAL_UINT8(4, n);
    Answer a;
    a.pass = out[0];
    a.reason = out[1];
    a.pairGeneration = out[2];
    a.configGeneration = out[3];
    return a;
}

} // namespace

void a_seed_then_a_verify_passes_on_the_newest_generation()
{
    TEST_ASSERT_EQUAL_UINT8(NvsEvidence::kOk, NvsEvidence::seed());

    const Answer a = verifyOn();
    TEST_ASSERT_EQUAL_UINT8(1, a.pass);
    TEST_ASSERT_EQUAL_UINT8(NvsEvidence::kOk, a.reason);
    TEST_ASSERT_EQUAL_UINT8(NvsEvidence::kNewestGeneration, a.pairGeneration);
    TEST_ASSERT_EQUAL_UINT8(NvsEvidence::kNewestGeneration, a.configGeneration);
}

void the_seed_writes_both_keys_of_both_documents()
{
    // The store is two INDEPENDENT snapshots, so a seed that left one key empty
    // would pass the load above while proving only half of what it claims.
    TEST_ASSERT_EQUAL_UINT8(NvsEvidence::kOk, NvsEvidence::seed());

    const uint8_t keys[4] = {kPairKeyA, kPairKeyB, kConfigKeyA, kConfigKeyB};
    for (uint8_t i = 0; i < 4; i++)
    {
        TEST_ASSERT_TRUE(blobs.rawLength(keys[i]) > 0);
    }
}

void the_two_generations_differ_in_what_is_stored()
{
    // The evidence rests on telling them apart: if the two encoded the same
    // bytes, a stale snapshot after the power cycle would read as a pass.
    uint8_t one[SnapshotCodec::kConfigBytes];
    uint8_t two[SnapshotCodec::kConfigBytes];
    const uint16_t n1 = SnapshotCodec::encodeConfig(NvsEvidence::configFor(1), 0, one, sizeof one);
    const uint16_t n2 = SnapshotCodec::encodeConfig(NvsEvidence::configFor(2), 0, two, sizeof two);
    TEST_ASSERT_TRUE(n1 > 0 && n1 == n2);
    TEST_ASSERT_TRUE(memcmp(one, two, n1) != 0);

    uint8_t p1[SnapshotCodec::kPairBytes];
    uint8_t p2[SnapshotCodec::kPairBytes];
    const uint16_t m1 = SnapshotCodec::encodePair(NvsEvidence::pairFor(1), 0, p1, sizeof p1);
    const uint16_t m2 = SnapshotCodec::encodePair(NvsEvidence::pairFor(2), 0, p2, sizeof p2);
    TEST_ASSERT_TRUE(m1 > 0 && m1 == m2);
    TEST_ASSERT_TRUE(memcmp(p1, p2, m1) != 0);
}

void an_unseeded_store_fails_rather_than_passing_empty()
{
    const Answer a = verifyOn();

    TEST_ASSERT_EQUAL_UINT8(0, a.pass);
    TEST_ASSERT_EQUAL_UINT8(NvsEvidence::kPairNotOk, a.reason);
    TEST_ASSERT_EQUAL_UINT8(0, a.pairGeneration);
}

void losing_the_newer_pair_snapshot_is_reported_as_the_generation()
{
    // The failure a stale read would produce: generation 1 is still sound, so
    // the load succeeds and it is the GENERATION that is wrong. A verification
    // that only asked "did something load" would call this a pass.
    TEST_ASSERT_EQUAL_UINT8(NvsEvidence::kOk, NvsEvidence::seed());

    // The newer snapshot is whichever key holds the higher generation.
    SnapshotHeader ha;
    SnapshotHeader hb;
    TEST_ASSERT_TRUE(SnapshotCodec::peek(blobs.raw(kPairKeyA), blobs.rawLength(kPairKeyA), kPairMagic, ha));
    TEST_ASSERT_TRUE(SnapshotCodec::peek(blobs.raw(kPairKeyB), blobs.rawLength(kPairKeyB), kPairMagic, hb));
    const uint8_t newer = (ha.generation > hb.generation) ? kPairKeyA : kPairKeyB;
    uint8_t scratch[SnapshotCodec::kPairBytes];
    uint16_t len = (uint16_t)sizeof scratch;
    TEST_ASSERT_TRUE(blobs.read(newer, scratch, len) == BlobRead::Ok);
    scratch[len - 1] ^= 0xFF; // break the CRC, leaving the older snapshot the only candidate
    TEST_ASSERT_TRUE(blobs.write(newer, scratch, len));

    const Answer a = verifyOn();
    TEST_ASSERT_EQUAL_UINT8(0, a.pass);
    // One snapshot left: Degraded, not Ok, which is the cost of a failed check
    // and is caught before the generation is ever compared.
    TEST_ASSERT_EQUAL_UINT8(NvsEvidence::kPairNotOk, a.reason);
    TEST_ASSERT_EQUAL_UINT8(NvsEvidence::kNewestGeneration - 1, a.pairGeneration);
}

void a_payload_too_small_writes_nothing()
{
    uint8_t out[3] = {0xAA, 0xAA, 0xAA};
    TEST_ASSERT_EQUAL_UINT8(0, NvsEvidence::verify(out, (uint8_t)sizeof out));
    TEST_ASSERT_EQUAL_UINT8(0xAA, out[0]);
}

void seeding_twice_leaves_the_same_arrangement()
{
    // The bench repeats a run after a failure, and a seed that stacked
    // generations would drift past 3 and fail its own verification.
    TEST_ASSERT_EQUAL_UINT8(NvsEvidence::kOk, NvsEvidence::seed());
    TEST_ASSERT_EQUAL_UINT8(NvsEvidence::kOk, NvsEvidence::seed());

    const Answer a = verifyOn();
    TEST_ASSERT_EQUAL_UINT8(1, a.pass);
    TEST_ASSERT_EQUAL_UINT8(NvsEvidence::kNewestGeneration, a.pairGeneration);
    TEST_ASSERT_EQUAL_UINT8(NvsEvidence::kNewestGeneration, a.configGeneration);
}

// The corrupted store, from which Setup must still be reachable. What matters
// is the WORD the load answers with: a key that reads as never written gives
// Blank, which is a first run and not the case. Both snapshots present and
// refused is Reset.
void the_corrupt_seed_leaves_both_documents_reset_and_not_blank()
{
    TEST_ASSERT_EQUAL_UINT8(NvsEvidence::kOk, NvsEvidence::seedCorrupt());

    PairStore pairs(kPairKeyA, kPairKeyB);
    PairSet set;
    TEST_ASSERT_EQUAL(LoadResult::Reset, pairs.load(set, PairValidate::check, PairSetEmpty()));

    ConfigStore configs(kConfigKeyA, kConfigKeyB);
    const ConfigDefaultsAround around = {&set};
    ConfigDocument doc;
    TEST_ASSERT_EQUAL(LoadResult::Reset, configs.load(doc, ConfigValidate::checkDocument, around));

    // And it lands over a store in use, which is what the bench has.
    blobs = MemoryBlobStore();
    TEST_ASSERT_EQUAL_UINT8(NvsEvidence::kOk, NvsEvidence::seed());
    TEST_ASSERT_EQUAL_UINT8(NvsEvidence::kOk, NvsEvidence::seedCorrupt());
    PairStore again(kPairKeyA, kPairKeyB);
    TEST_ASSERT_EQUAL(LoadResult::Reset, again.load(set, PairValidate::check, PairSetEmpty()));
}

// Geometry no evaluated value can reach, already stored: the document loads
// intact, with what it held before, and is exactly what a Save would refuse.
void the_unreachable_seed_is_loaded_intact_and_is_what_a_save_refuses()
{
    TEST_ASSERT_EQUAL_UINT8(NvsEvidence::kOk, NvsEvidence::seed());
    TEST_ASSERT_EQUAL_UINT8(NvsEvidence::kOk, NvsEvidence::seedUnreachable());

    PairStore pairs(kPairKeyA, kPairKeyB);
    PairSet set;
    TEST_ASSERT_EQUAL(LoadResult::Ok, pairs.load(set, PairValidate::check, PairSetEmpty()));

    ConfigStore configs(kConfigKeyA, kConfigKeyB);
    const ConfigDefaultsAround around = {&set};
    ConfigDocument doc;
    TEST_ASSERT_EQUAL(LoadResult::Ok, configs.load(doc, ConfigValidate::checkDocument, around));
    TEST_ASSERT_EQUAL_UINT32(NvsEvidence::kNewestGeneration + 1, configs.generation());

    TEST_ASSERT_EQUAL(ControlKind::Switch, doc.bridge.record.kind);
    TEST_ASSERT_EQUAL_UINT16(2100, doc.bridge.record.range.min);
    TEST_ASSERT_EQUAL_UINT16(2400, doc.bridge.record.range.max);
    TEST_ASSERT_EQUAL(ControlKind::Selector, doc.bridge.mode.kind);
    TEST_ASSERT_EQUAL_UINT16(910, doc.bridge.mode.boundaryUs);
    TEST_ASSERT_EQUAL_UINT16(2091, doc.bridge.mode.boundary2Us);
    TEST_ASSERT_EQUAL(ControlKind::Trigger, doc.bridge.switchCamera.kind);
    TEST_ASSERT_EQUAL_UINT16(800, doc.bridge.switchCamera.range.min);
    TEST_ASSERT_EQUAL_UINT16(900, doc.bridge.switchCamera.range.max);
    TEST_ASSERT_TRUE(doc.bridge.record.assigned());
    TEST_ASSERT_TRUE(doc.bridge.mode.assigned());
    TEST_ASSERT_TRUE(doc.bridge.switchCamera.assigned());

    // Nothing else moved: the cameras and the name the seed before it wrote.
    TEST_ASSERT_EQUAL_STRING("SeedGenTwo", doc.bridge.setupSsid);
    TEST_ASSERT_EQUAL_STRING("Seed two", doc.cameras[0].cameraName);

    // Commit's gate refuses it as a new document, and passes it where the
    // stored one already holds each control unchanged.
    TEST_ASSERT_FALSE(ConfigValidate::check(doc, set, nullptr).ok);
    TEST_ASSERT_TRUE(ConfigValidate::check(doc, set, &doc).ok);
}

// A control the store held assigned keeps its channel; the seed changes the
// geometry and nothing about where the pilot put the control.
void the_unreachable_geometry_keeps_an_assigned_controls_channel()
{
    ConfigDocument doc = NvsEvidence::configFor(2);
    doc.bridge.record.aux = 7;
    const ConfigDocument out = NvsEvidence::withUnreachableGeometry(doc);
    TEST_ASSERT_EQUAL_UINT8(7, out.bridge.record.aux);
    TEST_ASSERT_EQUAL_UINT8(2, out.bridge.mode.aux);
    TEST_ASSERT_EQUAL_UINT8(3, out.bridge.switchCamera.aux);
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(a_seed_then_a_verify_passes_on_the_newest_generation);
    RUN_TEST(the_seed_writes_both_keys_of_both_documents);
    RUN_TEST(the_two_generations_differ_in_what_is_stored);
    RUN_TEST(an_unseeded_store_fails_rather_than_passing_empty);
    RUN_TEST(losing_the_newer_pair_snapshot_is_reported_as_the_generation);
    RUN_TEST(a_payload_too_small_writes_nothing);
    RUN_TEST(seeding_twice_leaves_the_same_arrangement);
    RUN_TEST(the_corrupt_seed_leaves_both_documents_reset_and_not_blank);
    RUN_TEST(the_unreachable_seed_is_loaded_intact_and_is_what_a_save_refuses);
    RUN_TEST(the_unreachable_geometry_keeps_an_assigned_controls_channel);
    return UNITY_END();
}
