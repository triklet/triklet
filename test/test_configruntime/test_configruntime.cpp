#include <initializer_list>
#include <string.h>
#include <unity.h>

#include "ConfigDefaults.h"
#include "ConfigRuntime.h"
#include "BridgeIdentity.h"
#include "CameraScan.h"
#include "FactoryReset.h"
#include "MemoryBlobStore.h"
#include "ScriptedKeyStore.h"
#include "SnapshotCodec.h"
#include "StoreSeed.h"
#include "TextCopy.h"

void setUp()
{
    blobs = MemoryBlobStore();
    keys = ScriptedKeyStore();
}
void tearDown() {}

namespace
{

void pairSlot(PairSet &s, uint8_t slot)
{
    PairRecord &r = s.records[slot - 1];
    r.slot = slot;
    r.model = CameraModel::GoPro;
    r.bondLen = kCameraBondBytes;
    for (uint8_t i = 0; i < kCameraBondBytes; i++)
        r.bond[i] = (uint8_t)(0xB0 + slot + i);
}

bool sameConfig(const ConfigDocument &a, const ConfigDocument &b)
{
    uint8_t x[SnapshotCodec::kConfigBytes];
    uint8_t y[SnapshotCodec::kConfigBytes];
    const uint16_t nx = SnapshotCodec::encodeConfig(a, 0, x, (uint16_t)sizeof x);
    const uint16_t ny = SnapshotCodec::encodeConfig(b, 0, y, (uint16_t)sizeof y);
    return nx != 0 && nx == ny && memcmp(x, y, nx) == 0;
}

CameraRecord boundAt(uint8_t slot)
{
    CameraRecord r;
    r.slot = slot;
    r.model = CameraModel::GoPro;
    r.bondLen = kCameraBondBytes;
    for (uint8_t i = 0; i < kCameraBondBytes; i++)
        r.bond[i] = (uint8_t)(0xC0 + slot + i);
    return r;
}

} // namespace

static void first_boot_runs_on_defaults_and_says_so()
{
    ConfigRuntime rt;
    rt.begin();

    TEST_ASSERT_EQUAL(LoadResult::Blank, rt.pairResult());
    TEST_ASSERT_EQUAL(LoadResult::Blank, rt.configResult());
    TEST_ASSERT_TRUE(sameConfig(ConfigDefaults::make(PairSet()), rt.document()));
    TEST_ASSERT_FALSE(rt.reconciledChangePending());
    TEST_ASSERT_TRUE(ConfigValidate::check(rt.document(), rt.pairs()).ok);
}

static void a_bridge_in_service_loads_what_it_saved()
{
    PairSet paired;
    pairSlot(paired, 1);
    ConfigDocument saved = ConfigDefaults::make(paired);
    copyBounded(saved.bridge.setupSsid, "Quad7", kSetupSsidChars);
    saved.bridge.record.aux = 3;
    saved.bridge.record.range = Range{1600, 2100};

    TEST_ASSERT_TRUE(seedInService(paired, saved));

    keys.add(paired.records[0].bond, paired.records[0].bondLen);

    ConfigRuntime rt;
    rt.begin();

    TEST_ASSERT_EQUAL(LoadResult::Ok, rt.pairResult());
    TEST_ASSERT_EQUAL(LoadResult::Ok, rt.configResult());
    TEST_ASSERT_TRUE(sameConfig(saved, rt.document()));
    TEST_ASSERT_EQUAL_STRING("Quad7", rt.document().bridge.setupSsid);
    TEST_ASSERT_EQUAL_UINT8(3, rt.document().bridge.record.aux);
    TEST_ASSERT_FALSE(rt.reconciledChangePending());
    TEST_ASSERT_FALSE(rt.reconciliation().integrityLost(1));
}

static void a_rebuilt_entry_is_pending_until_a_commit_lands_it()
{
    PairSet one;
    pairSlot(one, 1);
    ConfigDocument withoutEntry = ConfigDefaults::make(PairSet());

    TEST_ASSERT_TRUE(seedInService(one, withoutEntry));

    keys.add(one.records[0].bond, one.records[0].bondLen);

    ConfigRuntime rt;
    rt.begin();

    TEST_ASSERT_EQUAL_UINT8(1, rt.reconciliation().entriesRebuilt);
    TEST_ASSERT_TRUE(rt.reconciledChangePending());
    TEST_ASSERT_TRUE(rt.document().cameras[0].used());
    TEST_ASSERT_TRUE(ConfigValidate::check(rt.document(), rt.pairs()).ok);

    TEST_ASSERT_TRUE(rt.commit(rt.document()).ok());
    TEST_ASSERT_FALSE(rt.reconciledChangePending());

    ConfigRuntime next;
    next.begin();
    TEST_ASSERT_EQUAL_UINT8(0, next.reconciliation().entriesRebuilt);
    TEST_ASSERT_TRUE(next.document().cameras[0].used());
    TEST_ASSERT_EQUAL_STRING("CAM1", next.document().cameras[0].osdName);
}

static void a_refused_save_changes_nothing()
{
    ConfigRuntime rt;
    rt.begin();

    ConfigDocument bad = rt.document();
    bad.bridge.mode.kind = ControlKind::Switch;
    bad.bridge.mode.aux = 5;

    const CommitResult r = rt.commit(bad);
    TEST_ASSERT_EQUAL(CommitStatus::Invalid, r.status);
    TEST_ASSERT_FALSE(r.verdict.ok);
    TEST_ASSERT_EQUAL_UINT8(0, rt.document().bridge.mode.aux);
    TEST_ASSERT_EQUAL(LoadResult::Blank, rt.configResult());
}

static void the_first_save_on_a_new_bridge_is_not_degraded()
{
    ConfigRuntime rt;
    rt.begin();

    ConfigDocument doc = rt.document();
    doc.bridge.record.aux = 2;
    doc.bridge.record.range = Range{1600, 2100};
    TEST_ASSERT_TRUE(rt.commit(doc).ok());
    TEST_ASSERT_EQUAL(LoadResult::Ok, rt.configResult());
    TEST_ASSERT_EQUAL(LoadResult::Blank, rt.pairResult());

    ConfigRuntime next;
    next.begin();
    TEST_ASSERT_EQUAL(LoadResult::Ok, next.configResult());
    TEST_ASSERT_EQUAL(LoadResult::Blank, next.pairResult());
    TEST_ASSERT_EQUAL_UINT8(2, next.document().bridge.record.aux);
}

static void a_storage_failure_leaves_the_previous_document()
{
    PairSet none;
    ConfigDocument saved = ConfigDefaults::make(none);
    copyBounded(saved.bridge.setupSsid, "Before", kSetupSsidChars);

    TEST_ASSERT_TRUE(seedInService(none, saved));

    ConfigRuntime rt;
    rt.begin();

    ConfigDocument after = saved;
    copyBounded(after.bridge.setupSsid, "After", kSetupSsidChars);

    blobs.failNextWrite(kConfigKeyA);
    blobs.failNextWrite(kConfigKeyB);
    TEST_ASSERT_EQUAL(CommitStatus::StorageError, rt.commit(after).status);
    TEST_ASSERT_EQUAL_STRING("Before", rt.document().bridge.setupSsid);

    ConfigRuntime next;
    next.begin();
    TEST_ASSERT_EQUAL_STRING("Before", next.document().bridge.setupSsid);
}

static void an_empty_key_store_reports_every_pairing_unusable()
{
    PairSet paired;
    pairSlot(paired, 1);
    pairSlot(paired, 2);

    TEST_ASSERT_TRUE(seedInService(paired, ConfigDefaults::make(paired)));

    ConfigRuntime rt;
    rt.begin();

    TEST_ASSERT_TRUE(rt.reconciliation().integrityLost(1));
    TEST_ASSERT_TRUE(rt.reconciliation().integrityLost(2));
    TEST_ASSERT_FALSE(rt.reconciliation().integrityLost(3));
    TEST_ASSERT_TRUE(rt.pairs().records[0].used());
    TEST_ASSERT_TRUE(rt.pairs().records[1].used());
    TEST_ASSERT_FALSE(rt.reconciledChangePending());
}

static void the_load_in_two_halves_ends_where_begin_does()
{
    PairSet paired;
    pairSlot(paired, 1);
    pairSlot(paired, 2);
    ConfigDocument saved = ConfigDefaults::make(paired);
    copyBounded(saved.bridge.setupSsid, "Quad7", kSetupSsidChars);
    TEST_ASSERT_TRUE(seedInService(paired, saved));
    keys.add(paired.records[0].bond, paired.records[0].bondLen);
    const uint8_t orphan[kCameraBondBytes] = {0xEE};
    keys.add(orphan, kCameraBondBytes);

    keys.asked = 0;
    ConfigRuntime split;
    split.load();
    TEST_ASSERT_EQUAL_UINT16(0, keys.asked);
    TEST_ASSERT_EQUAL(LoadResult::Ok, split.pairResult());
    TEST_ASSERT_TRUE(sameConfig(saved, split.document()));
    TEST_ASSERT_FALSE(split.reconciliation().integrityLost(2));
    TEST_ASSERT_EQUAL_UINT8(0, split.reconciliation().orphanBonds);

    split.reconcileBonds();
    TEST_ASSERT_TRUE(keys.asked > 0);
    TEST_ASSERT_FALSE(split.reconciliation().integrityLost(1));
    TEST_ASSERT_TRUE(split.reconciliation().integrityLost(2));
    TEST_ASSERT_EQUAL_UINT8(1, split.reconciliation().orphanBonds);
    TEST_ASSERT_EQUAL_UINT8(1, split.reconciliation().bondsRemoved);
    TEST_ASSERT_EQUAL_UINT8(1, keys.bondCount());

    ConfigRuntime whole;
    whole.begin();
    TEST_ASSERT_TRUE(sameConfig(whole.document(), split.document()));
    TEST_ASSERT_EQUAL_UINT8(whole.reconciliation().integrity, split.reconciliation().integrity);
    TEST_ASSERT_EQUAL(whole.reconciledChangePending(), split.reconciledChangePending());
}

static void a_pair_store_reset_deletes_no_bond()
{
    const PairSet paired = onePairedGoPro();
    TEST_ASSERT_TRUE(seedInService(paired, ConfigDefaults::make(paired)));
    keys.add(paired.records[0].bond, paired.records[0].bondLen);
    blobs.failBootLoad(kPairKeyA, kPairKeyB);

    ConfigRuntime rt;
    rt.begin();
    TEST_ASSERT_EQUAL(LoadResult::Reset, rt.pairResult());
    TEST_ASSERT_EQUAL_UINT8(0, rt.reconciliation().orphanBonds);
    TEST_ASSERT_EQUAL_UINT8(1, keys.bondCount());

    ConfigRuntime next;
    next.begin();
    TEST_ASSERT_EQUAL(LoadResult::Ok, next.pairResult());
    TEST_ASSERT_FALSE(next.reconciliation().integrityLost(1));
}

static const uint8_t kDocumentKeys[] = {kPairKeyA, kPairKeyB, kConfigKeyA, kConfigKeyB};

static void a_pair_read_that_fails_once_loads_on_the_second()
{
    const PairSet paired = onePairedGoPro();
    TEST_ASSERT_TRUE(seedInService(paired, ConfigDefaults::make(paired)));
    TEST_ASSERT_TRUE(keys.add(paired.records[0].bond, paired.records[0].bondLen));
    const CameraRecord orphan = boundAt(20);
    TEST_ASSERT_TRUE(keys.add(orphan.bond, orphan.bondLen));
    blobs.failNextRead(kPairKeyA);
    blobs.failNextRead(kPairKeyB);

    ConfigRuntime rt;
    rt.begin();
    TEST_ASSERT_EQUAL(LoadResult::Ok, rt.pairResult());
    TEST_ASSERT_EQUAL_UINT8(1, rt.pairs().records[0].slot);
    TEST_ASSERT_EQUAL_MEMORY(paired.records[0].bond, rt.pairs().records[0].bond, kCameraBondBytes);
    TEST_ASSERT_EQUAL_UINT8(1, rt.reconciliation().orphanBonds);
    TEST_ASSERT_FALSE(keys.holds(orphan.bond, orphan.bondLen));
    TEST_ASSERT_EQUAL_UINT8(1, rt.bondCount());
}

static void a_config_read_that_fails_once_loads_on_the_second()
{
    PairSet none;
    ConfigDocument saved = ConfigDefaults::make(none);
    copyBounded(saved.bridge.setupSsid, "Kept", kSetupSsidChars);
    TEST_ASSERT_TRUE(seedInService(none, saved));
    ConfigRuntime clean;
    clean.begin();
    blobs.failNextRead(kConfigKeyA);
    blobs.failNextRead(kConfigKeyB);

    ConfigRuntime rt;
    rt.begin();
    TEST_ASSERT_EQUAL(LoadResult::Ok, rt.configResult());
    TEST_ASSERT_EQUAL_STRING("Kept", rt.document().bridge.setupSsid);
    TEST_ASSERT_EQUAL_UINT32(clean.configGeneration(), rt.configGeneration());
    TEST_ASSERT_FALSE(rt.reconciledChangePending());
}

static void a_blank_store_is_read_once_and_loads_the_defaults()
{
    ConfigRuntime rt;
    rt.begin();
    TEST_ASSERT_EQUAL(LoadResult::Blank, rt.pairResult());
    TEST_ASSERT_EQUAL(LoadResult::Blank, rt.configResult());
    const PairSet none;
    TEST_ASSERT_TRUE(sameConfig(ConfigDefaults::make(none), rt.document()));
    for (uint8_t key : kDocumentKeys)
    {
        TEST_ASSERT_EQUAL_UINT16(1, blobs.reads(key));
    }
}

static void unusable_keys_still_load_reset_after_the_second_read()
{
    for (uint8_t key : kDocumentKeys)
    {
        TEST_ASSERT_TRUE(placeJunk(key));
    }

    ConfigRuntime rt;
    rt.begin();
    TEST_ASSERT_EQUAL(LoadResult::Reset, rt.pairResult());
    TEST_ASSERT_EQUAL(LoadResult::Reset, rt.configResult());
    for (uint8_t key : kDocumentKeys)
    {
        TEST_ASSERT_EQUAL_UINT16(2, blobs.reads(key));
    }
}

static void one_corrupted_snapshot_is_degraded_not_reset()
{
    PairSet none;
    ConfigDocument saved = ConfigDefaults::make(none);
    copyBounded(saved.bridge.setupSsid, "Kept", kSetupSsidChars);

    TEST_ASSERT_TRUE(seedInService(none, saved));
    blobs.corruptNextRead(kConfigKeyA, 12);

    ConfigRuntime rt;
    rt.begin();

    TEST_ASSERT_EQUAL(LoadResult::Degraded, rt.configResult());
    TEST_ASSERT_EQUAL(LoadResult::Ok, rt.pairResult());
    TEST_ASSERT_EQUAL_STRING("Kept", rt.document().bridge.setupSsid);
}

static void the_first_camera_commits_its_record_then_its_entry()
{
    ConfigRuntime rt;
    rt.begin();

    CameraRecord r = boundAt(1);
    TEST_ASSERT_TRUE(rt.persistPaired(r));
    TEST_ASSERT_EQUAL_STRING("Camera 1", r.cameraName);
    TEST_ASSERT_EQUAL_STRING("CAM1", r.osdName);

    TEST_ASSERT_EQUAL(1, rt.pairs().records[0].slot);
    TEST_ASSERT_EQUAL_MEMORY(r.bond, rt.pairs().records[0].bond, kCameraBondBytes);
    const CameraConfig &c = rt.document().cameras[0];
    TEST_ASSERT_EQUAL(1, c.slot);
    TEST_ASSERT_EQUAL(1, c.priorityRank);
    TEST_ASSERT_EQUAL_STRING("Camera 1", c.cameraName);
    TEST_ASSERT_EQUAL_STRING("CAM1", c.osdName);
    TEST_ASSERT_EQUAL(LoadResult::Ok, rt.configResult());
    TEST_ASSERT_FALSE(rt.reconciledChangePending());

    ConfigRuntime next;
    next.begin();
    TEST_ASSERT_EQUAL(LoadResult::Ok, next.pairResult());
    TEST_ASSERT_EQUAL(LoadResult::Ok, next.configResult());
    TEST_ASSERT_TRUE(sameConfig(rt.document(), next.document()));
    TEST_ASSERT_EQUAL(1, next.pairs().records[0].slot);
}

static void a_pair_record_that_does_not_commit_pairs_nothing()
{
    ConfigRuntime rt;
    rt.begin();
    const ConfigDocument before = rt.document();

    blobs.failNextWrite(kPairKeyA);
    CameraRecord r = boundAt(1);
    TEST_ASSERT_FALSE(rt.persistPaired(r));
    TEST_ASSERT_FALSE(rt.pairs().records[0].used());
    TEST_ASSERT_TRUE(sameConfig(before, rt.document()));

    ConfigRuntime next;
    next.begin();
    TEST_ASSERT_EQUAL(LoadResult::Blank, next.pairResult());
}

static void an_entry_that_does_not_commit_still_pairs_and_reads_degraded()
{
    ConfigRuntime rt;
    rt.begin();

    blobs.failNextWrite(kConfigKeyA);
    CameraRecord r = boundAt(1);
    TEST_ASSERT_TRUE(rt.persistPaired(r));
    TEST_ASSERT_EQUAL_STRING("CAM1", r.osdName);
    TEST_ASSERT_EQUAL(1, rt.pairs().records[0].slot);
    TEST_ASSERT_EQUAL_STRING("Camera 1", rt.document().cameras[0].cameraName);
    TEST_ASSERT_EQUAL(LoadResult::Degraded, rt.configResult());
    TEST_ASSERT_TRUE(rt.reconciledChangePending());

    ConfigRuntime between;
    between.begin();
    TEST_ASSERT_EQUAL(LoadResult::Ok, between.pairResult());
    TEST_ASSERT_TRUE(sameConfig(rt.document(), between.document()));

    TEST_ASSERT_TRUE(rt.commit(rt.document()).ok());
    TEST_ASSERT_EQUAL(LoadResult::Ok, rt.configResult());
    TEST_ASSERT_FALSE(rt.reconciledChangePending());
}

static void an_occupied_slot_is_refused()
{
    ConfigRuntime rt;
    rt.begin();

    CameraRecord first = boundAt(1);
    TEST_ASSERT_TRUE(rt.persistPaired(first));
    CameraRecord again = boundAt(1);
    again.bond[0] = 0x55;
    TEST_ASSERT_FALSE(rt.persistPaired(again));
    TEST_ASSERT_EQUAL_MEMORY(first.bond, rt.pairs().records[0].bond, kCameraBondBytes);

    CameraRecord none = boundAt(1);
    none.slot = 0;
    TEST_ASSERT_FALSE(rt.persistPaired(none));
}

static void a_later_camera_takes_the_lowest_priority()
{
    ConfigRuntime rt;
    rt.begin();

    CameraRecord a = boundAt(1);
    CameraRecord b = boundAt(2);
    TEST_ASSERT_TRUE(rt.persistPaired(a));
    TEST_ASSERT_TRUE(rt.persistPaired(b));
    TEST_ASSERT_EQUAL(1, rt.document().cameras[0].priorityRank);
    TEST_ASSERT_EQUAL(2, rt.document().cameras[1].priorityRank);
    TEST_ASSERT_EQUAL_STRING("CAM2", b.osdName);
}

static void a_released_bond_leaves_the_key_store()
{
    ConfigRuntime rt;
    rt.begin();

    const CameraRecord r = boundAt(1);
    TEST_ASSERT_TRUE(keys.add(r.bond, r.bondLen));
    rt.releaseBond(r);
    TEST_ASSERT_FALSE(keys.holds(r.bond, r.bondLen));
}

static void the_boot_restores_the_set_in_the_stored_order()
{
    ConfigRuntime rt;
    rt.begin();
    CameraRecord a = boundAt(1);
    CameraRecord b = boundAt(2);
    TEST_ASSERT_TRUE(rt.persistPaired(a));
    TEST_ASSERT_TRUE(rt.persistPaired(b));

    ConfigDocument doc = rt.document();
    doc.cameras[0].priorityRank = 2;
    doc.cameras[1].priorityRank = 1;
    strcpy(doc.cameras[1].cameraName, "Chest");
    TEST_ASSERT_TRUE(rt.commit(doc).ok());

    ConfigRuntime next;
    next.begin();
    CameraDrivers drivers;
    CameraScan scan(drivers);
    CameraSet set(scan, 10000);
    next.restoreSet(set);

    TEST_ASSERT_EQUAL(2, set.count());
    TEST_ASSERT_EQUAL(2, set.byPriority(0)->slot);
    TEST_ASSERT_EQUAL(1, set.byPriority(1)->slot);
    TEST_ASSERT_EQUAL_STRING("Chest", set.bySlot(2)->cameraName);
    TEST_ASSERT_EQUAL_STRING("CAM1", set.bySlot(1)->osdName);
    TEST_ASSERT_EQUAL_MEMORY(b.bond, set.bySlot(2)->bond, kCameraBondBytes);
}

void bondAll(uint8_t n)
{
    for (uint8_t s = 1; s <= n; s++)
    {
        const CameraRecord r = boundAt(s);
        TEST_ASSERT_TRUE(keys.add(r.bond, r.bondLen));
    }
}

static void remove_commits_the_record_then_the_entry_then_drops_the_bond()
{
    ConfigRuntime rt;
    rt.begin();
    bondAll(3);
    for (uint8_t s = 1; s <= 3; s++)
    {
        CameraRecord r = boundAt(s);
        TEST_ASSERT_TRUE(rt.persistPaired(r));
    }

    TEST_ASSERT_TRUE(rt.removeCamera(2).ok());
    TEST_ASSERT_FALSE(rt.pairs().records[1].used());
    TEST_ASSERT_FALSE(rt.document().cameras[1].used());
    TEST_ASSERT_EQUAL(1, rt.document().cameras[0].priorityRank);
    TEST_ASSERT_EQUAL_MESSAGE(2, rt.document().cameras[2].priorityRank, "the order kept a gap");
    const CameraRecord two = boundAt(2);
    const CameraRecord one = boundAt(1);
    TEST_ASSERT_FALSE_MESSAGE(keys.holds(two.bond, two.bondLen), "the bond outlived the record");
    TEST_ASSERT_TRUE_MESSAGE(keys.holds(one.bond, one.bondLen), "Remove took another camera's bond");
    TEST_ASSERT_EQUAL(LoadResult::Ok, rt.configResult());

    ConfigRuntime next;
    next.begin();
    TEST_ASSERT_FALSE(next.pairs().records[1].used());
    TEST_ASSERT_TRUE(sameConfig(rt.document(), next.document()));

    const CommitResult none = rt.removeCamera(2);
    TEST_ASSERT_EQUAL(CommitStatus::Invalid, none.status);
    TEST_ASSERT_EQUAL(ConfigReason::SlotNotPaired, none.verdict.reason);
}

static void a_removed_slot_is_taken_again_and_inherits_nothing()
{
    ConfigRuntime rt;
    rt.begin();
    for (uint8_t s = 1; s <= 3; s++)
    {
        CameraRecord r = boundAt(s);
        TEST_ASSERT_TRUE(rt.persistPaired(r));
    }
    ConfigDocument doc = rt.document();
    strcpy(doc.cameras[2].cameraName, "Old Wing");
    strcpy(doc.cameras[2].osdName, "WING");
    TEST_ASSERT_TRUE(rt.commit(doc).ok());

    TEST_ASSERT_TRUE(rt.removeCamera(3).ok());
    CameraRecord again = boundAt(3);
    again.bond[0] = 0x5A;
    TEST_ASSERT_TRUE(rt.persistPaired(again));
    TEST_ASSERT_EQUAL(3, rt.pairs().records[2].slot);
    TEST_ASSERT_EQUAL_STRING("CAM3", rt.document().cameras[2].osdName);
    TEST_ASSERT_EQUAL_STRING("Camera 3", rt.document().cameras[2].cameraName);
    TEST_ASSERT_EQUAL(3, rt.document().cameras[2].priorityRank);
}

static void a_remove_that_does_not_commit_changes_nothing()
{
    ConfigRuntime rt;
    rt.begin();
    bondAll(1);
    CameraRecord r = boundAt(1);
    TEST_ASSERT_TRUE(rt.persistPaired(r));

    blobs.failNextWrite(kPairKeyA);
    blobs.failNextWrite(kPairKeyB);
    TEST_ASSERT_EQUAL(CommitStatus::StorageError, rt.removeCamera(1).status);
    TEST_ASSERT_TRUE(rt.pairs().records[0].used());
    TEST_ASSERT_TRUE(rt.document().cameras[0].used());
    TEST_ASSERT_TRUE(keys.holds(r.bond, r.bondLen));
}

static void removing_a_camera_with_a_lost_bond_clears_its_condition()
{
    ConfigRuntime rt;
    rt.begin();
    bondAll(2);
    for (uint8_t s = 1; s <= 2; s++)
    {
        CameraRecord r = boundAt(s);
        TEST_ASSERT_TRUE(rt.persistPaired(r));
    }
    const CameraRecord two = boundAt(2);
    TEST_ASSERT_TRUE(keys.removeBond(two.bond, two.bondLen));

    ConfigRuntime next;
    next.begin();
    TEST_ASSERT_TRUE(next.reconciliation().integrityLost(2));
    TEST_ASSERT_FALSE(next.reconciliation().integrityLost(1));

    CameraDrivers drivers;
    CameraScan scan(drivers);
    CameraSet set(scan, 10000);
    next.restoreSet(set);
    TEST_ASSERT_FALSE(set.usable(*set.bySlot(2)));
    TEST_ASSERT_TRUE(set.usable(*set.bySlot(1)));

    TEST_ASSERT_TRUE(next.removeCamera(2).ok());
    TEST_ASSERT_FALSE(next.reconciliation().integrityLost(2));
}

static void pairThrough(ConfigRuntime &rt, uint8_t n)
{
    bondAll(n);
    for (uint8_t s = 1; s <= n; s++)
    {
        CameraRecord r = boundAt(s);
        TEST_ASSERT_TRUE(rt.persistPaired(r));
    }
}

static CameraRecord candidateOf(CameraModel model)
{
    CameraRecord r = boundAt(40);
    r.slot = 0;
    r.model = model;
    return r;
}

static void a_key_store_below_its_ceiling_has_room_and_is_left_alone()
{
    ConfigRuntime rt;
    rt.begin();
    pairThrough(rt, 2);
    const CameraRecord orphan = boundAt(20);
    TEST_ASSERT_TRUE(keys.add(orphan.bond, orphan.bondLen));

    TEST_ASSERT_TRUE(rt.makeRoomForBond(candidateOf(CameraModel::GoPro)));
    TEST_ASSERT_EQUAL_UINT8(3, rt.bondCount());
    TEST_ASSERT_TRUE(keys.holds(orphan.bond, orphan.bondLen));
}

static void a_full_key_store_gives_up_its_orphans_and_has_room()
{
    ConfigRuntime rt;
    rt.begin();
    pairThrough(rt, 7);
    const CameraRecord orphan = boundAt(20);
    TEST_ASSERT_TRUE(keys.add(orphan.bond, orphan.bondLen));
    TEST_ASSERT_EQUAL_UINT8(kCameraSlots, rt.bondCount());

    TEST_ASSERT_TRUE(rt.makeRoomForBond(candidateOf(CameraModel::GoPro)));
    TEST_ASSERT_EQUAL_UINT8(7, rt.bondCount());
    TEST_ASSERT_FALSE(keys.holds(orphan.bond, orphan.bondLen));
    for (uint8_t s = 1; s <= 7; s++)
    {
        const CameraRecord r = boundAt(s);
        TEST_ASSERT_TRUE_MESSAGE(keys.holds(r.bond, r.bondLen), "a paired camera's bond was taken");
    }
}

static void a_full_key_store_that_keeps_its_orphan_has_no_room()
{
    ConfigRuntime rt;
    rt.begin();
    pairThrough(rt, 7);
    const CameraRecord orphan = boundAt(20);
    TEST_ASSERT_TRUE(keys.add(orphan.bond, orphan.bondLen));

    keys.failNextRemove();
    TEST_ASSERT_FALSE(rt.makeRoomForBond(candidateOf(CameraModel::GoPro)));
    TEST_ASSERT_EQUAL_UINT8(kCameraSlots, rt.bondCount());

    TEST_ASSERT_TRUE(rt.makeRoomForBond(candidateOf(CameraModel::GoPro)));
    TEST_ASSERT_EQUAL_UINT8(7, rt.bondCount());
}

static void bootPastAFullSetWithAResetPairLoad(ConfigRuntime &rt, uint8_t paired)
{
    ConfigRuntime before;
    before.begin();
    pairThrough(before, paired);
    blobs.failBootLoad(kPairKeyA, kPairKeyB);
    rt.begin();
    TEST_ASSERT_EQUAL(LoadResult::Reset, rt.pairResult());
}

static void a_full_key_store_after_a_pair_reset_gives_up_nothing()
{
    ConfigRuntime rt;
    bootPastAFullSetWithAResetPairLoad(rt, kCameraSlots);

    TEST_ASSERT_FALSE(rt.makeRoomForBond(candidateOf(CameraModel::GoPro)));
    TEST_ASSERT_EQUAL_UINT8(kCameraSlots, rt.bondCount());
}

static void a_pairing_after_a_pair_reset_leaves_the_set_unknown()
{
    ConfigRuntime rt;
    bootPastAFullSetWithAResetPairLoad(rt, kCameraSlots - 1);
    TEST_ASSERT_TRUE(placeJunk(kPairKeyA));
    TEST_ASSERT_TRUE(placeJunk(kPairKeyB));
    CameraRecord r = boundAt(kCameraSlots);
    TEST_ASSERT_TRUE(keys.add(r.bond, r.bondLen));
    TEST_ASSERT_TRUE(rt.persistPaired(r));

    TEST_ASSERT_FALSE(rt.makeRoomForBond(candidateOf(CameraModel::GoPro)));
    TEST_ASSERT_EQUAL_UINT8(kCameraSlots, rt.bondCount());
    rt.reconcileBonds();
    TEST_ASSERT_EQUAL_UINT8(kCameraSlots, rt.bondCount());
}

static void a_pairing_after_a_failed_read_keeps_the_stored_set()
{
    ConfigRuntime rt;
    bootPastAFullSetWithAResetPairLoad(rt, 2);
    CameraRecord r = boundAt(3);
    TEST_ASSERT_FALSE(rt.persistPaired(r));

    ConfigRuntime next;
    next.begin();
    TEST_ASSERT_EQUAL(LoadResult::Ok, next.pairResult());
    TEST_ASSERT_TRUE(next.pairs().records[0].used());
    TEST_ASSERT_TRUE(next.pairs().records[1].used());
    TEST_ASSERT_FALSE(next.pairs().records[2].used());
}

static void only_an_unread_set_that_reads_now_would_be_replaced()
{
    ConfigRuntime rt;
    bootPastAFullSetWithAResetPairLoad(rt, 2);
    TEST_ASSERT_TRUE(rt.pairingWouldReplaceStoredSet());

    ConfigRuntime read;
    read.begin();
    TEST_ASSERT_EQUAL(LoadResult::Ok, read.pairResult());
    TEST_ASSERT_FALSE(read.pairingWouldReplaceStoredSet());

    TEST_ASSERT_TRUE(placeJunk(kPairKeyA));
    TEST_ASSERT_TRUE(placeJunk(kPairKeyB));
    TEST_ASSERT_FALSE(rt.pairingWouldReplaceStoredSet());
}

static void a_camera_that_keeps_its_own_key_needs_no_room()
{
    ConfigRuntime rt;
    rt.begin();
    pairThrough(rt, 7);
    const CameraRecord orphan = boundAt(20);
    TEST_ASSERT_TRUE(keys.add(orphan.bond, orphan.bondLen));

    keys.failNextRemove();
    TEST_ASSERT_TRUE(rt.makeRoomForBond(candidateOf(CameraModel::OsmoNano)));
    TEST_ASSERT_EQUAL_UINT8(kCameraSlots, rt.bondCount());
}

static void the_set_follows_a_saved_order_and_names()
{
    ConfigRuntime rt;
    rt.begin();
    CameraDrivers drivers;
    CameraScan scan(drivers);
    CameraSet set(scan, 10000);
    for (uint8_t s = 1; s <= 3; s++)
    {
        CameraRecord r = boundAt(s);
        TEST_ASSERT_TRUE(rt.persistPaired(r));
        set.add(r.model, r.bond, r.bondLen, r.cameraName, r.osdName);
    }

    ConfigDocument doc = rt.document();
    doc.cameras[0].priorityRank = 3;
    doc.cameras[2].priorityRank = 1;
    strcpy(doc.cameras[2].cameraName, "Chest");
    strcpy(doc.cameras[2].osdName, "CHST");
    TEST_ASSERT_TRUE(rt.commit(doc).ok());
    rt.syncSet(set);

    TEST_ASSERT_EQUAL(3, set.byPriority(0)->slot);
    TEST_ASSERT_EQUAL(2, set.byPriority(1)->slot);
    TEST_ASSERT_EQUAL(1, set.byPriority(2)->slot);
    TEST_ASSERT_EQUAL_STRING("Chest", set.bySlot(3)->cameraName);
    TEST_ASSERT_EQUAL_STRING("CHST", set.bySlot(3)->osdName);
}

static void geometry_from_before_the_fixed_axis_loads_and_is_judged_only_when_edited()
{
    PairSet paired;
    pairSlot(paired, 1);

    ConfigDocument legacy = ConfigDefaults::make(paired);
    legacy.bridge.record.kind = ControlKind::Switch;
    legacy.bridge.record.aux = 1;
    legacy.bridge.record.range = {2100, 2400};
    legacy.bridge.mode.kind = ControlKind::Selector;
    legacy.bridge.mode.aux = 2;
    legacy.bridge.mode.boundaryUs = 2095;
    {
        PairStore pairs(kPairKeyA, kPairKeyB);
        ConfigStore configs(kConfigKeyA, kConfigKeyB);
        for (int i = 0; i < 2; i++)
        {
            TEST_ASSERT_TRUE(pairs.commit(paired, PairValidate::check).ok());
            TEST_ASSERT_TRUE(configs.commit(legacy, ConfigValidate::checkDocument).ok());
        }
    }

    ConfigRuntime rt;
    rt.begin();
    TEST_ASSERT_EQUAL_MESSAGE(LoadResult::Ok, rt.configResult(),
                              "a document from before the fixed axis was not loaded intact");
    TEST_ASSERT_TRUE(sameConfig(legacy, rt.document()));

    CameraRecord b = boundAt(2);
    TEST_ASSERT_TRUE(rt.persistPaired(b));
    TEST_ASSERT_FALSE_MESSAGE(rt.reconciledChangePending(),
                              "the pairing's commit was refused over an untouched control");

    ConfigDocument other = rt.document();
    other.bridge.switchCamera.kind = ControlKind::Trigger;
    other.bridge.switchCamera.aux = 3;
    other.bridge.switchCamera.range = {1800, 2100};
    TEST_ASSERT_TRUE(rt.commit(other).ok());

    ConfigDocument edited = rt.document();
    edited.bridge.record.range = {2100, 2300};
    const CommitResult r = rt.commit(edited);
    TEST_ASSERT_EQUAL(CommitStatus::Invalid, r.status);
    TEST_ASSERT_EQUAL((int)ConfigReason::RangeUnreachable, (int)r.verdict.reason);

    edited.bridge.record.range = {1800, 2100};
    TEST_ASSERT_TRUE(rt.commit(edited).ok());
}

struct TwoCameras
{
    PairSet paired;
    ConfigDocument saved;
};

static TwoCameras seedTwoCameras()
{
    TwoCameras t;
    pairSlot(t.paired, 1);
    pairSlot(t.paired, 2);
    t.saved = ConfigDefaults::make(t.paired);
    copyBounded(t.saved.bridge.setupSsid, "Quad7", kSetupSsidChars);
    t.saved.bridge.osdSend = false;
    t.saved.bridge.cameraFunction = false;
    t.saved.bridge.record.aux = 3;
    t.saved.bridge.record.range = Range{1600, 2100};
    copyBounded(t.saved.cameras[0].osdName, "NOSE", kCameraOsdNameChars);
    t.saved.cameras[0].priorityRank = 2;
    t.saved.cameras[1].priorityRank = 1;
    TEST_ASSERT_TRUE(seedInService(t.paired, t.saved));
    TEST_ASSERT_TRUE(keys.add(t.paired.records[0].bond, t.paired.records[0].bondLen));
    TEST_ASSERT_TRUE(keys.add(t.paired.records[1].bond, t.paired.records[1].bondLen));
    return t;
}

static void assertFirstRun()
{
    ConfigRuntime rt;
    rt.begin();
    TEST_ASSERT_EQUAL(LoadResult::Blank, rt.pairResult());
    TEST_ASSERT_EQUAL(LoadResult::Blank, rt.configResult());
    TEST_ASSERT_TRUE(sameConfig(ConfigDefaults::make(PairSet()), rt.document()));
    for (uint8_t slot = 1; slot <= kCameraSlots; slot++)
    {
        TEST_ASSERT_FALSE(rt.pairs().records[slot - 1].used());
        TEST_ASSERT_FALSE(rt.reconciliation().integrityLost(slot));
    }
    TEST_ASSERT_FALSE(rt.reconciledChangePending());
    TEST_ASSERT_EQUAL_UINT8(0, keys.bondCount());
}

static const uint8_t kFactoryAddress[kIdentityAddressBytes] = {0x90, 0xDA, 0x72, 0x84, 0x8E, 0x96};

struct Entropy
{
    uint8_t bytes[kIdentityEntropyBytes];

    explicit Entropy(uint8_t first)
    {
        for (uint8_t i = 0; i < kIdentityEntropyBytes; i++)
        {
            bytes[i] = (uint8_t)(first + 7 * i);
        }
    }
};

static bool sameAddress(const uint8_t *a, const uint8_t *b)
{
    return memcmp(a, b, kIdentityAddressBytes) == 0;
}

static BridgeIdentity recorded()
{
    BridgeIdentity id;
    TEST_ASSERT_TRUE(IdentityRecord::load(id));
    return id;
}

static void a_factory_reset_leaves_a_first_run_bridge()
{
    seedTwoCameras();

    BridgeIdentity none;
    TEST_ASSERT_FALSE(IdentityRecord::load(none));

    TEST_ASSERT_TRUE(FactoryReset::run(kFactoryAddress, Entropy(0x41).bytes));
    for (uint8_t key : {kConfigKeyA, kConfigKeyB, kPairKeyA, kPairKeyB})
    {
        TEST_ASSERT_EQUAL_UINT16(0, blobs.rawLength(key));
    }
    assertFirstRun();
    TEST_ASSERT_FALSE(sameAddress(recorded().address, kFactoryAddress));
}

static void assertPresentable(const BridgeIdentity &id)
{
    TEST_ASSERT_EQUAL_HEX8(0x02, id.address[0] & 0x03);
    TEST_ASSERT_TRUE(id.address[kIdentityAddressBytes - 1] >= 0x10);
}

static void a_new_identity_is_never_the_one_held()
{
    const Entropy e(0x41);
    const BridgeIdentity first = IdentityRecord::choose(kFactoryAddress, e.bytes);
    assertPresentable(first);

    const BridgeIdentity again = IdentityRecord::choose(first.address, e.bytes);
    TEST_ASSERT_FALSE(sameAddress(again.address, first.address));
    assertPresentable(again);

    uint8_t zero[kIdentityEntropyBytes] = {};
    assertPresentable(IdentityRecord::choose(kFactoryAddress, zero));
}

static void the_identity_persists_until_the_next_factory_reset()
{
    seedTwoCameras();
    TEST_ASSERT_TRUE(FactoryReset::run(kFactoryAddress, Entropy(0x41).bytes));

    const BridgeIdentity first = recorded();
    {
        ConfigRuntime rt;
        rt.begin();
        ConfigDocument doc = rt.document();
        doc.bridge.osdSend = false;
        TEST_ASSERT_EQUAL(CommitStatus::Ok, rt.commit(doc).status);
    }
    const BridgeIdentity after = recorded();
    TEST_ASSERT_EQUAL_UINT8_ARRAY(first.address, after.address, kIdentityAddressBytes);

    TEST_ASSERT_TRUE(FactoryReset::run(first.address, Entropy(0x9C).bytes));
    TEST_ASSERT_FALSE(sameAddress(first.address, recorded().address));
}

static void an_identity_that_does_not_land_leaves_the_one_held()
{
    seedTwoCameras();
    TEST_ASSERT_TRUE(FactoryReset::run(kFactoryAddress, Entropy(0x41).bytes));
    const BridgeIdentity first = recorded();

    blobs.failNextWrite(kIdentityKey);
    TEST_ASSERT_FALSE(FactoryReset::run(first.address, Entropy(0x9C).bytes));
    TEST_ASSERT_EQUAL_UINT8_ARRAY(first.address, recorded().address, kIdentityAddressBytes);

    TEST_ASSERT_TRUE(FactoryReset::run(first.address, Entropy(0x9C).bytes));
    TEST_ASSERT_FALSE(sameAddress(first.address, recorded().address));
}

static void a_damaged_identity_record_is_no_record()
{
    TEST_ASSERT_TRUE(FactoryReset::run(kFactoryAddress, Entropy(0x41).bytes));

    BridgeIdentity id;
    blobs.corruptNextRead(kIdentityKey, 9);
    TEST_ASSERT_FALSE(IdentityRecord::load(id));
    blobs.failNextRead(kIdentityKey);
    TEST_ASSERT_FALSE(IdentityRecord::load(id));
    TEST_ASSERT_TRUE(IdentityRecord::load(id));
}

static void an_interrupted_factory_reset_starts_and_can_be_repeated()
{
    const uint8_t stops[] = {kConfigKeyA, kConfigKeyB, kPairKeyA, kPairKeyB, kDetailsKey};
    for (uint8_t stop : stops)
    {
        blobs = MemoryBlobStore();
        keys = ScriptedKeyStore();
        seedTwoCameras();

        blobs.failNextErase(stop);
        TEST_ASSERT_FALSE(FactoryReset::run(kFactoryAddress, Entropy(0x41).bytes));
        {
            ConfigRuntime rt;
            rt.begin();
            for (uint8_t slot = 1; slot <= kCameraSlots; slot++)
            {
                TEST_ASSERT_FALSE(rt.reconciliation().integrityLost(slot));
            }
        }
        TEST_ASSERT_TRUE(FactoryReset::run(kFactoryAddress, Entropy(0x41).bytes));
        assertFirstRun();
    }

    blobs = MemoryBlobStore();
    keys = ScriptedKeyStore();
    seedTwoCameras();
    keys.failNextRemove();
    TEST_ASSERT_FALSE(FactoryReset::run(kFactoryAddress, Entropy(0x41).bytes));
    assertFirstRun();

    BridgeIdentity id;
    TEST_ASSERT_FALSE(IdentityRecord::load(id));
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(first_boot_runs_on_defaults_and_says_so);
    RUN_TEST(a_bridge_in_service_loads_what_it_saved);
    RUN_TEST(a_rebuilt_entry_is_pending_until_a_commit_lands_it);
    RUN_TEST(a_refused_save_changes_nothing);
    RUN_TEST(the_first_save_on_a_new_bridge_is_not_degraded);
    RUN_TEST(a_storage_failure_leaves_the_previous_document);
    RUN_TEST(an_empty_key_store_reports_every_pairing_unusable);
    RUN_TEST(the_load_in_two_halves_ends_where_begin_does);
    RUN_TEST(a_pair_store_reset_deletes_no_bond);
    RUN_TEST(a_pair_read_that_fails_once_loads_on_the_second);
    RUN_TEST(a_config_read_that_fails_once_loads_on_the_second);
    RUN_TEST(a_blank_store_is_read_once_and_loads_the_defaults);
    RUN_TEST(unusable_keys_still_load_reset_after_the_second_read);
    RUN_TEST(one_corrupted_snapshot_is_degraded_not_reset);
    RUN_TEST(the_first_camera_commits_its_record_then_its_entry);
    RUN_TEST(a_pair_record_that_does_not_commit_pairs_nothing);
    RUN_TEST(an_entry_that_does_not_commit_still_pairs_and_reads_degraded);
    RUN_TEST(an_occupied_slot_is_refused);
    RUN_TEST(a_later_camera_takes_the_lowest_priority);
    RUN_TEST(a_released_bond_leaves_the_key_store);
    RUN_TEST(the_boot_restores_the_set_in_the_stored_order);
    RUN_TEST(remove_commits_the_record_then_the_entry_then_drops_the_bond);
    RUN_TEST(a_removed_slot_is_taken_again_and_inherits_nothing);
    RUN_TEST(a_remove_that_does_not_commit_changes_nothing);
    RUN_TEST(removing_a_camera_with_a_lost_bond_clears_its_condition);
    RUN_TEST(a_key_store_below_its_ceiling_has_room_and_is_left_alone);
    RUN_TEST(a_full_key_store_gives_up_its_orphans_and_has_room);
    RUN_TEST(a_full_key_store_that_keeps_its_orphan_has_no_room);
    RUN_TEST(a_full_key_store_after_a_pair_reset_gives_up_nothing);
    RUN_TEST(a_pairing_after_a_pair_reset_leaves_the_set_unknown);
    RUN_TEST(a_pairing_after_a_failed_read_keeps_the_stored_set);
    RUN_TEST(only_an_unread_set_that_reads_now_would_be_replaced);
    RUN_TEST(a_camera_that_keeps_its_own_key_needs_no_room);
    RUN_TEST(the_set_follows_a_saved_order_and_names);
    RUN_TEST(geometry_from_before_the_fixed_axis_loads_and_is_judged_only_when_edited);
    RUN_TEST(a_factory_reset_leaves_a_first_run_bridge);
    RUN_TEST(a_new_identity_is_never_the_one_held);
    RUN_TEST(the_identity_persists_until_the_next_factory_reset);
    RUN_TEST(an_identity_that_does_not_land_leaves_the_one_held);
    RUN_TEST(a_damaged_identity_record_is_no_record);
    RUN_TEST(an_interrupted_factory_reset_starts_and_can_be_repeated);
    return UNITY_END();
}
