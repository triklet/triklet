// Reconcile::run's four rows across the pair, configuration and key stores,
// each constructed from a paired set, a configuration document and a scripted
// key store, plus the post-condition that makes them persist: the reconciled
// document is one commit accepts.
//
// NOTHING HERE VALIDATES A REAL BOND STORE. ScriptedKeyStore models what a
// list-backed key store can do to a caller -- an enumeration that compacts
// under a removal, a removal that refuses -- so a pass says Reconcile survives
// those. The NimBLE adapter is 6b's and its evidence is a device's to give.

#include <string.h>
#include <unity.h>

#include "ConfigDefaults.h"
#include "ConfigValidate.h"
#include "MemoryBlobStore.h"
#include "Reconcile.h"
#include "ScriptedKeyStore.h"
#include "SnapshotStore.h"

void setUp()
{
    blobs = MemoryBlobStore();
    keys = ScriptedKeyStore();
}
void tearDown() {}

namespace
{

// A deterministic bond per slot, so a test can say "the key store holds slot
// three's bond" without caring what the bytes are.
void bondFor(uint8_t slot, uint8_t *out)
{
    for (uint8_t i = 0; i < kCameraBondBytes; i++)
        out[i] = (uint8_t)(0xB0 + slot + i);
}

void pairSlot(PairSet &s, uint8_t slot)
{
    PairRecord &r = s.records[slot - 1];
    r.slot = slot;
    r.model = CameraModel::GoPro;
    r.bondLen = kCameraBondBytes;
    bondFor(slot, r.bond);
}

PairSet pairedThrough(uint8_t highest)
{
    PairSet s;
    for (uint8_t slot = 1; slot <= highest; slot++)
        pairSlot(s, slot);
    return s;
}

// The key store as the platform would hold it for a healthy set.
void bondEverySlot(const PairSet &s)
{
    for (uint8_t i = 0; i < kCameraSlots; i++)
    {
        if (s.records[i].used())
            keys.add(s.records[i].bond, s.records[i].bondLen);
    }
}

// A bond belonging to no slot in any set here. 0x10 and up cannot collide with
// bondFor's 0xB0 and up.
void addOrphan(uint8_t tag)
{
    uint8_t b[kCameraBondBytes];
    for (uint8_t i = 0; i < kCameraBondBytes; i++)
        b[i] = (uint8_t)(0x10 + tag + i);
    keys.add(b, kCameraBondBytes);
}

struct ConfigValid
{
    const PairSet *paired;
    Verdict operator()(const ConfigDocument &d) const { return ConfigValidate::check(d, *paired); }
};

} // namespace

void a_consistent_set_reconciles_to_nothing()
{
    const PairSet p = pairedThrough(3);
    ConfigDocument d = ConfigDefaults::make(p);
    bondEverySlot(p);

    const Reconciliation r = Reconcile::run(p, d);
    TEST_ASSERT_EQUAL_UINT8(0, r.orphanBonds);
    TEST_ASSERT_EQUAL_UINT8(0, r.entriesDropped);
    TEST_ASSERT_EQUAL_UINT8(0, r.entriesRebuilt);
    TEST_ASSERT_EQUAL_UINT8(0, r.integrity);
    TEST_ASSERT_FALSE(r.configChanged());
    TEST_ASSERT_EQUAL_UINT8(3, keys.bondCount());
}

// ROW ONE: a bond no PairRecord names -- pairing interrupted before its commit,
// or a remove interrupted after it. Delete it; no condition.
void a_bond_no_record_names_is_deleted()
{
    const PairSet p = pairedThrough(2);
    ConfigDocument d = ConfigDefaults::make(p);
    bondEverySlot(p);
    addOrphan(1);

    const Reconciliation r = Reconcile::run(p, d);
    TEST_ASSERT_EQUAL_UINT8(1, r.orphanBonds);
    TEST_ASSERT_EQUAL_UINT8(1, r.bondsRemoved);
    TEST_ASSERT_EQUAL_UINT8(2, keys.bondCount());
    TEST_ASSERT_EQUAL_UINT8(0, r.integrity);
}

// The enumeration COMPACTS under a removal. A forward walk by index would skip
// the bond after each one it took, so three adjacent orphans catch it and one
// would not.
void deleting_one_orphan_does_not_skip_the_next()
{
    const PairSet p = pairedThrough(1);
    ConfigDocument d = ConfigDefaults::make(p);
    bondEverySlot(p);
    addOrphan(1);
    addOrphan(2);
    addOrphan(3);
    TEST_ASSERT_EQUAL_UINT8(4, keys.bondCount());

    const Reconciliation r = Reconcile::run(p, d);
    TEST_ASSERT_EQUAL_UINT8(3, r.orphanBonds);
    TEST_ASSERT_EQUAL_UINT8(3, r.bondsRemoved);
    TEST_ASSERT_EQUAL_UINT8(1, keys.bondCount());
    TEST_ASSERT_TRUE(keys.holds(p.records[0].bond, p.records[0].bondLen));
}

void a_key_store_that_refuses_leaves_the_orphan_and_raises_nothing()
{
    const PairSet p = pairedThrough(1);
    ConfigDocument d = ConfigDefaults::make(p);
    bondEverySlot(p);
    addOrphan(1);
    keys.failNextRemove();

    const Reconciliation r = Reconcile::run(p, d);
    TEST_ASSERT_EQUAL_UINT8(1, r.orphanBonds);
    TEST_ASSERT_EQUAL_UINT8(0, r.bondsRemoved);
    TEST_ASSERT_EQUAL_UINT8(2, keys.bondCount());
    TEST_ASSERT_EQUAL_UINT8(0, r.integrity);
}

// ROW TWO: a CameraConfig with no PairRecord -- a remove interrupted after the
// record went. Drop the entry; no condition.
void an_entry_whose_record_is_gone_is_dropped()
{
    const PairSet full = pairedThrough(3);
    ConfigDocument d = ConfigDefaults::make(full);

    PairSet p = full;
    p.records[1] = PairRecord(); // slot 2 removed, ConfigStore never written

    bondEverySlot(p);

    const Reconciliation r = Reconcile::run(p, d);
    TEST_ASSERT_EQUAL_UINT8(1, r.entriesDropped);
    TEST_ASSERT_EQUAL_UINT8(0, r.entriesRebuilt);
    TEST_ASSERT_FALSE(d.cameras[1].used());
    TEST_ASSERT_TRUE(r.configChanged());
    TEST_ASSERT_EQUAL_UINT8(0, r.integrity);
}

// ROW THREE: a PairRecord with no CameraConfig -- pairing interrupted after its
// commit, or a loss of all valid configuration. Rebuild the default entry.
void a_record_with_no_entry_is_rebuilt_from_the_defaults()
{
    const PairSet p = pairedThrough(2);
    ConfigDocument d = ConfigDefaults::make(p);
    d.cameras[1] = CameraConfig(); // slot 2's entry never landed

    bondEverySlot(p);

    const Reconciliation r = Reconcile::run(p, d);
    TEST_ASSERT_EQUAL_UINT8(1, r.entriesRebuilt);
    TEST_ASSERT_EQUAL_UINT8(2, d.cameras[1].slot);
    TEST_ASSERT_EQUAL_STRING("Camera 2", d.cameras[1].cameraName);
    TEST_ASSERT_EQUAL_STRING("CAM2", d.cameras[1].osdName);
}

// The OSD name: a rebuilt entry is named by the lowest CAMn no other entry
// holds, not by its slot. Slot 1 wears CAM2 here, so slot 2's rebuilt entry is
// Camera 1 / CAM1.
void a_rebuilt_entry_takes_the_lowest_free_camn_not_its_slots()
{
    const PairSet p = pairedThrough(2);
    ConfigDocument d = ConfigDefaults::make(p);
    strcpy(d.cameras[0].osdName, "CAM2");
    d.cameras[1] = CameraConfig();

    bondEverySlot(p);

    const Reconciliation r = Reconcile::run(p, d);
    TEST_ASSERT_EQUAL_UINT8(1, r.entriesRebuilt);
    TEST_ASSERT_EQUAL_UINT8(2, d.cameras[1].slot);
    TEST_ASSERT_EQUAL_STRING("Camera 1", d.cameras[1].cameraName);
    TEST_ASSERT_EQUAL_STRING("CAM1", d.cameras[1].osdName);
}

// Every drop lands before any rebuild: an entry with no record frees its name
// for the camera rebuilt in the same pass, whatever their slot order.
void a_dropped_entry_frees_its_name_for_a_rebuilt_one()
{
    PairSet p;
    pairSlot(p, 1);

    ConfigDocument d;
    d.bridge = ConfigDefaults::make(p).bridge;
    d.cameras[2] = ConfigDefaults::makeCamera(3, d); // no record: dropped
    d.cameras[2].priorityRank = 1;
    TEST_ASSERT_EQUAL_STRING("CAM1", d.cameras[2].osdName);
    // slot 1 has a record but no entry: rebuilt

    keys.add(p.records[0].bond, p.records[0].bondLen);

    const Reconciliation r = Reconcile::run(p, d);
    TEST_ASSERT_EQUAL_UINT8(1, r.entriesDropped);
    TEST_ASSERT_EQUAL_UINT8(1, r.entriesRebuilt);
    TEST_ASSERT_EQUAL_STRING("CAM1", d.cameras[0].osdName);
}

// A rebuilt entry takes the LOWEST PRIORITY -- the largest rank, since rank 1
// is the highest. Slot 1 is the rebuilt one here precisely so slot order
// cannot be mistaken for priority order.
void a_rebuilt_entry_takes_the_lowest_priority_not_its_slot_order()
{
    const PairSet p = pairedThrough(3);
    ConfigDocument d = ConfigDefaults::make(p);
    d.cameras[0] = CameraConfig(); // slot 1's entry is the missing one
    d.cameras[1].priorityRank = 1;
    d.cameras[2].priorityRank = 2;

    bondEverySlot(p);

    const Reconciliation r = Reconcile::run(p, d);
    TEST_ASSERT_EQUAL_UINT8(1, r.entriesRebuilt);
    TEST_ASSERT_EQUAL_UINT8(1, d.cameras[1].priorityRank); // survivors keep order
    TEST_ASSERT_EQUAL_UINT8(2, d.cameras[2].priorityRank);
    TEST_ASSERT_EQUAL_UINT8(3, d.cameras[0].priorityRank); // rebuilt goes last
}

// ROW FOUR: a PairRecord whose bond the key store does not hold. A
// PairingIntegrity condition on that slot; the record STAYS.
void a_record_whose_bond_the_key_store_lost_raises_pairing_integrity()
{
    const PairSet p = pairedThrough(3);
    ConfigDocument d = ConfigDefaults::make(p);

    keys.add(p.records[0].bond, p.records[0].bondLen);
    keys.add(p.records[2].bond, p.records[2].bondLen); // slot 2's keys are gone

    const Reconciliation r = Reconcile::run(p, d);
    TEST_ASSERT_TRUE(r.integrityLost(2));
    TEST_ASSERT_FALSE(r.integrityLost(1));
    TEST_ASSERT_FALSE(r.integrityLost(3));
    // The record and its entry are left alone: only the user removes a camera.
    TEST_ASSERT_EQUAL_UINT8(2, d.cameras[1].slot);
    TEST_ASSERT_EQUAL_UINT8(0, r.entriesDropped);
    TEST_ASSERT_EQUAL_UINT8(0, r.orphanBonds);
    // A slot outside 1..8 reads false, not a shift by a width the mask lacks.
    TEST_ASSERT_FALSE(r.integrityLost(0));
    TEST_ASSERT_FALSE(r.integrityLost(9));
}

// ROW FOUR, BY MODEL. A camera that keeps its OWN pairing registration has no
// bond here to lose, so a key store that says nothing about it is not reporting
// a lost bond -- it is being asked a question that does not apply to the model.
//
// The obvious wrong fix -- turning row four off -- passes every other case in
// this file, so the GoPro in the same set is asserted here too.
void a_camera_that_keeps_its_own_pairing_is_not_lost_when_the_key_store_is_silent()
{
    PairSet p = pairedThrough(3);
    p.records[1].model = CameraModel::OsmoNano; // slot 2 remembers us itself
    ConfigDocument d = ConfigDefaults::make(p);

    keys.add(p.records[0].bond, p.records[0].bondLen); // slot 1's bond, and only it

    const Reconciliation r = Reconcile::run(p, d);
    TEST_ASSERT_FALSE_MESSAGE(r.integrityLost(2),
                              "a camera holding its own pairing was called unusable "
                              "for a bond the bridge never stored");
    TEST_ASSERT_FALSE(r.integrityLost(1));
    // ...and row four still works for the model the key store CAN answer for:
    // slot 3 is a GoPro whose bond is missing, and that is a real lost bond.
    TEST_ASSERT_TRUE_MESSAGE(r.integrityLost(3),
                             "row four stopped reporting a GoPro's lost bond");
}

// THE POST-CONDITION. Commit wants the used ranks to be exactly 1..N, so a
// drop must compact and a rebuild must not leave a gap -- otherwise commit
// refuses the document reconciliation just produced and the bridge
// reconciles forever.
void a_reconciled_document_is_one_commit_accepts()
{
    const PairSet full = pairedThrough(3);
    ConfigDocument d = ConfigDefaults::make(full);

    PairSet p = full;
    p.records[1] = PairRecord();   // slot 2 removed        -> row two
    d.cameras[2] = CameraConfig(); // slot 3's entry lost   -> row three

    bondEverySlot(p);

    const Reconciliation r = Reconcile::run(p, d);
    TEST_ASSERT_EQUAL_UINT8(1, r.entriesDropped);
    TEST_ASSERT_EQUAL_UINT8(1, r.entriesRebuilt);

    const Verdict v = ConfigValidate::check(d, p);
    TEST_ASSERT_TRUE_MESSAGE(v.ok, "Reconcile produced a document commit would refuse");
    TEST_ASSERT_EQUAL_UINT8(1, d.cameras[0].priorityRank);
    TEST_ASSERT_EQUAL_UINT8(2, d.cameras[2].priorityRank);

    // And it really commits, rather than merely satisfying the validator.
    ConfigStore store(kConfigKeyA, kConfigKeyB);
    const ConfigValid valid{&p};
    TEST_ASSERT_TRUE(store.commit(d, valid).ok());
}

// All four at once: what a power loss mid-Remove can leave when the key store
// has also lost a camera's keys.
void the_four_rows_compose()
{
    PairSet p;
    pairSlot(p, 1);
    pairSlot(p, 2);

    ConfigDocument d;
    d.bridge = ConfigDefaults::make(p).bridge;
    d.cameras[1] = ConfigDefaults::makeCamera(2, d);
    d.cameras[1].priorityRank = 1;
    d.cameras[2] = ConfigDefaults::makeCamera(3, d); // no record: row two
    d.cameras[2].priorityRank = 2;
    // slot 1 has a record but no entry: row three

    keys.add(p.records[1].bond, p.records[1].bondLen); // slot 2 only
    addOrphan(7);                                      // row one
    // slot 1's keys are absent: row four

    const Reconciliation r = Reconcile::run(p, d);
    TEST_ASSERT_EQUAL_UINT8(1, r.orphanBonds);
    TEST_ASSERT_EQUAL_UINT8(1, r.bondsRemoved);
    TEST_ASSERT_EQUAL_UINT8(1, r.entriesDropped);
    TEST_ASSERT_EQUAL_UINT8(1, r.entriesRebuilt);
    TEST_ASSERT_TRUE(r.integrityLost(1));
    TEST_ASSERT_FALSE(r.integrityLost(2));

    const Verdict v = ConfigValidate::check(d, p);
    TEST_ASSERT_TRUE_MESSAGE(v.ok, "the composed repair must still commit");
    TEST_ASSERT_EQUAL_UINT8(1, d.cameras[1].priorityRank);
    TEST_ASSERT_EQUAL_UINT8(2, d.cameras[0].priorityRank);
}

// Row one on its own, as a bind asks for it: the orphans go, the
// paired cameras' bonds stay, and nothing else is judged.
void row_one_alone_removes_the_orphans_and_judges_nothing_else()
{
    const PairSet p = pairedThrough(2);
    keys.add(p.records[1].bond, p.records[1].bondLen); // slot 2 only: slot 1's are absent
    addOrphan(1);
    addOrphan(2);

    Reconciliation r;
    Reconcile::orphans(p, r);
    TEST_ASSERT_EQUAL_UINT8(2, r.orphanBonds);
    TEST_ASSERT_EQUAL_UINT8(2, r.bondsRemoved);
    TEST_ASSERT_EQUAL_UINT8(1, keys.bondCount());
    TEST_ASSERT_TRUE(keys.holds(p.records[1].bond, p.records[1].bondLen));
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(0, r.integrity, "row four ran with row one");
}

// Row four on its own, as a product whose key store answers late asks for it:
// the lost slots, and no bond removed.
void row_four_alone_names_the_lost_slots_and_removes_nothing()
{
    const PairSet p = pairedThrough(3);
    keys.add(p.records[0].bond, p.records[0].bondLen);
    addOrphan(1);

    TEST_ASSERT_EQUAL_UINT8(0x06, Reconcile::integrity(p));
    TEST_ASSERT_EQUAL_UINT8(2, keys.bondCount());
    TEST_ASSERT_EQUAL_UINT8(0, Reconcile::integrity(PairSet()));
}

// Rows one and four together, as a product whose key store answers late asks
// for them; asked again, the counts are that call's, not a running total.
void the_bond_rows_count_each_call_alone()
{
    const PairSet p = pairedThrough(2);
    keys.add(p.records[1].bond, p.records[1].bondLen);
    addOrphan(1);
    addOrphan(2);

    Reconciliation r;
    r.entriesDropped = 1;
    Reconcile::bonds(p, r);
    TEST_ASSERT_EQUAL_UINT8(2, r.orphanBonds);
    TEST_ASSERT_EQUAL_UINT8(2, r.bondsRemoved);
    TEST_ASSERT_EQUAL_UINT8(0x01, r.integrity);
    TEST_ASSERT_EQUAL_UINT8(1, keys.bondCount());

    addOrphan(3);
    Reconcile::bonds(p, r);
    TEST_ASSERT_EQUAL_UINT8(1, r.orphanBonds);
    TEST_ASSERT_EQUAL_UINT8(1, r.bondsRemoved);
    TEST_ASSERT_EQUAL_UINT8(0x01, r.integrity);
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(1, r.entriesDropped, "the entry rows are not the bond rows' to clear");
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(a_consistent_set_reconciles_to_nothing);
    RUN_TEST(a_bond_no_record_names_is_deleted);
    RUN_TEST(deleting_one_orphan_does_not_skip_the_next);
    RUN_TEST(a_key_store_that_refuses_leaves_the_orphan_and_raises_nothing);
    RUN_TEST(an_entry_whose_record_is_gone_is_dropped);
    RUN_TEST(a_record_with_no_entry_is_rebuilt_from_the_defaults);
    RUN_TEST(a_rebuilt_entry_takes_the_lowest_free_camn_not_its_slots);
    RUN_TEST(a_dropped_entry_frees_its_name_for_a_rebuilt_one);
    RUN_TEST(a_rebuilt_entry_takes_the_lowest_priority_not_its_slot_order);
    RUN_TEST(a_record_whose_bond_the_key_store_lost_raises_pairing_integrity);
    RUN_TEST(a_camera_that_keeps_its_own_pairing_is_not_lost_when_the_key_store_is_silent);
    RUN_TEST(a_reconciled_document_is_one_commit_accepts);
    RUN_TEST(the_four_rows_compose);
    RUN_TEST(row_one_alone_removes_the_orphans_and_judges_nothing_else);
    RUN_TEST(row_four_alone_names_the_lost_slots_and_removes_nothing);
    RUN_TEST(the_bond_rows_count_each_call_alone);
    return UNITY_END();
}
