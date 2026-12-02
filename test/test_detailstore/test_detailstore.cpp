// The cameras' connection details over MemoryBlobStore: what is kept, for
// which camera, and when flash is written. A pass says the store's rules are
// right, never that NVS behaves or that a camera's handles hold.

#include <initializer_list>
#include <string.h>
#include <unity.h>

#include "DetailStore.h"
#include "FactoryReset.h"
#include "MemoryBlobStore.h"
#include "ScriptedKeyStore.h"

void setUp()
{
    blobs = MemoryBlobStore();
    keys = ScriptedKeyStore();
}
void tearDown() {}

namespace
{

BleBond address(uint8_t n)
{
    BleBond b;
    for (uint8_t i = 0; i < 6; i++)
        b.addr[i] = (uint8_t)(0xC0 + n + i);
    b.type = 1;
    return b;
}

CameraRecord camera(uint8_t slot, uint8_t n)
{
    CameraRecord r;
    r.slot = slot;
    r.model = CameraModel::GoPro;
    r.bondLen = address(n).pack(r.bond);
    return r;
}

CameraDetails details(uint8_t n, const char *version)
{
    CameraDetails d;
    d.of = address(n);
    for (uint8_t h = 0; h < CameraDetails::kHandles; h++)
        d.handle[h] = (uint16_t)(0x0100 * n + 40 + h);
    d.verLen = (uint8_t)strlen(version);
    memcpy(d.ver, version, d.verLen);
    return d;
}

// What a bridge that has just started holds for this camera.
bool afterRestart(const CameraRecord &r, CameraDetails &out)
{
    DetailStore next;
    next.begin();
    return next.stored(r, out);
}

} // namespace

static void a_new_bridge_holds_nothing()
{
    DetailStore store;
    store.begin();

    CameraDetails d;
    TEST_ASSERT_FALSE(store.stored(camera(1, 1), d));
}

static void what_is_learned_in_setup_is_written_and_survives_a_restart()
{
    DetailStore store;
    store.begin();
    store.enterSetup();
    TEST_ASSERT_EQUAL_UINT16(0, blobs.rawLength(kDetailsKey)); // entering SETUP alone writes nothing

    const CameraDetails was = details(1, "H23.01.02.32.00");
    store.learned(3, was);
    TEST_ASSERT_EQUAL_UINT16(DetailStore::kBytes, blobs.rawLength(kDetailsKey));

    CameraDetails d;
    TEST_ASSERT_TRUE(afterRestart(camera(3, 1), d));
    TEST_ASSERT_TRUE(d == was);
}

// Nothing is written in RUN. What was learned there serves the power-up it was
// learned in, and reaches flash only if SETUP is entered.
static void what_is_learned_in_run_is_written_when_setup_is_entered()
{
    DetailStore store;
    store.begin();

    const CameraDetails was = details(1, "H23.01.02.32.00");
    store.learned(1, was);
    TEST_ASSERT_EQUAL_UINT16(0, blobs.rawLength(kDetailsKey));

    CameraDetails d;
    TEST_ASSERT_TRUE(store.stored(camera(1, 1), d));
    TEST_ASSERT_TRUE(d == was);
    TEST_ASSERT_FALSE(afterRestart(camera(1, 1), d));

    store.enterSetup();
    TEST_ASSERT_EQUAL_UINT16(DetailStore::kBytes, blobs.rawLength(kDetailsKey));
    TEST_ASSERT_TRUE(afterRestart(camera(1, 1), d));
    TEST_ASSERT_TRUE(d == was);
}

static void details_serve_only_the_camera_they_were_learned_from()
{
    DetailStore store;
    store.begin();
    store.enterSetup();
    store.learned(2, details(1, "H23.01.02.32.00"));

    CameraDetails d;
    TEST_ASSERT_TRUE(store.stored(camera(2, 1), d));
    // Another camera paired into the slot since, and the same camera in
    // another slot.
    TEST_ASSERT_FALSE(store.stored(camera(2, 7), d));
    TEST_ASSERT_FALSE(store.stored(camera(3, 1), d));

    CameraRecord wrongType = camera(2, 1);
    wrongType.bond[6] ^= 1;
    TEST_ASSERT_FALSE(store.stored(wrongType, d));

    CameraRecord noBond = camera(2, 1);
    noBond.bondLen = 0;
    TEST_ASSERT_FALSE(store.stored(noBond, d));
    TEST_ASSERT_FALSE(store.stored(camera(0, 1), d));
    TEST_ASSERT_FALSE(store.stored(camera(kCameraSlots + 1, 1), d));
}

static void each_slot_keeps_its_own()
{
    DetailStore store;
    store.begin();
    store.enterSetup();
    const CameraDetails first = details(1, "H23.01.02.32.00");
    const CameraDetails last = details(2, "H22.01.02.10.00");
    store.learned(1, first);
    store.learned(kCameraSlots, last);

    CameraDetails d;
    TEST_ASSERT_TRUE(afterRestart(camera(1, 1), d));
    TEST_ASSERT_TRUE(d == first);
    TEST_ASSERT_TRUE(afterRestart(camera(kCameraSlots, 2), d));
    TEST_ASSERT_TRUE(d == last);
}

// A camera updated since reports another version and is learned again; the
// same details learned again are not a write.
static void only_a_difference_is_written()
{
    DetailStore store;
    store.begin();
    store.enterSetup();
    const CameraDetails was = details(1, "H23.01.02.32.00");
    store.learned(1, was);

    // Armed, and still armed after details that change nothing: the next
    // write, the changed version's, is the one that does not land.
    blobs.failNextWrite(kDetailsKey);
    store.learned(1, was);
    CameraDetails d;
    TEST_ASSERT_TRUE(afterRestart(camera(1, 1), d));

    const CameraDetails now = details(1, "H23.01.02.40.00");
    store.learned(1, now);
    TEST_ASSERT_TRUE(store.stored(camera(1, 1), d));
    TEST_ASSERT_TRUE(d == now); // this power-up has what it learned
    TEST_ASSERT_TRUE(afterRestart(camera(1, 1), d));
    TEST_ASSERT_TRUE(d == was); // the next one has what landed

    store.learned(1, details(1, "H23.01.02.41.00"));
    TEST_ASSERT_TRUE(afterRestart(camera(1, 1), d));
    TEST_ASSERT_TRUE(d.sameVersion("H23.01.02.41.00", 15));
}

static void details_that_cannot_be_checked_are_not_kept()
{
    DetailStore store;
    store.begin();
    store.enterSetup();

    CameraDetails none = details(1, "");
    store.learned(1, none);
    CameraDetails tooLong = details(1, "x");
    tooLong.verLen = CameraDetails::kVersionChars + 1;
    store.learned(1, tooLong);
    store.learned(0, details(1, "H23.01.02.32.00"));
    store.learned(kCameraSlots + 1, details(1, "H23.01.02.32.00"));

    CameraDetails d;
    TEST_ASSERT_FALSE(store.stored(camera(1, 1), d));
    TEST_ASSERT_EQUAL_UINT16(0, blobs.rawLength(kDetailsKey));

    // An empty version matches nothing, an empty one included.
    TEST_ASSERT_FALSE(none.sameVersion("", 0));
}

// Every octet of the record is under the magic, the schema or the CRC.
static void a_damaged_record_is_no_record()
{
    {
        DetailStore store;
        store.begin();
        store.enterSetup();
        store.learned(1, details(1, "H23.01.02.32.00"));
    }
    CameraDetails d;
    for (uint16_t at : {(uint16_t)0, (uint16_t)4, (uint16_t)6, (uint16_t)(DetailStore::kBytes / 2),
                        (uint16_t)(DetailStore::kBytes - 1)})
    {
        blobs.corruptNextRead(kDetailsKey, at);
        TEST_ASSERT_FALSE(afterRestart(camera(1, 1), d));
    }
    blobs.failNextRead(kDetailsKey);
    TEST_ASSERT_FALSE(afterRestart(camera(1, 1), d));
    TEST_ASSERT_TRUE(afterRestart(camera(1, 1), d)); // the record itself was never touched

    // A record that is not this one's length.
    const uint8_t stub[4] = {0x43, 0x42, 0x44, 0x54};
    TEST_ASSERT_TRUE(blobs.write(kDetailsKey, stub, sizeof stub));
    TEST_ASSERT_FALSE(afterRestart(camera(1, 1), d));
}

static void a_factory_reset_erases_them()
{
    {
        DetailStore store;
        store.begin();
        store.enterSetup();
        store.learned(1, details(1, "H23.01.02.32.00"));
    }
    const uint8_t held[kIdentityAddressBytes] = {0x90, 0xDA, 0x72, 0x84, 0x8E, 0x96};
    const uint8_t entropy[kIdentityEntropyBytes] = {0x41, 0x42, 0x43, 0x44, 0x45, 0x46};
    TEST_ASSERT_TRUE(FactoryReset::run(held, entropy));

    TEST_ASSERT_EQUAL_UINT16(0, blobs.rawLength(kDetailsKey));
    CameraDetails d;
    TEST_ASSERT_FALSE(afterRestart(camera(1, 1), d));
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(a_new_bridge_holds_nothing);
    RUN_TEST(what_is_learned_in_setup_is_written_and_survives_a_restart);
    RUN_TEST(what_is_learned_in_run_is_written_when_setup_is_entered);
    RUN_TEST(details_serve_only_the_camera_they_were_learned_from);
    RUN_TEST(each_slot_keeps_its_own);
    RUN_TEST(only_a_difference_is_written);
    RUN_TEST(details_that_cannot_be_checked_are_not_kept);
    RUN_TEST(a_damaged_record_is_no_record);
    RUN_TEST(a_factory_reset_erases_them);
    return UNITY_END();
}
