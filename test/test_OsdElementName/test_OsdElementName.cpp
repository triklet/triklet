// The page names what each family's OSD tab calls the bridge's
// element, in its own language, from the family the snapshot identifies. The
// snapshot carries the identifier and no element name of its own.

#include <string.h>
#include <unity.h>

#include "FcState.h"
#include "SetupSnapshot.h"
#include "SnapshotJson.h"

void setUp() {}
void tearDown() {}

namespace
{

bool has(const char *doc, const char *fragment)
{
    return strstr(doc, fragment) != nullptr;
}

void serialise(FcVariant v, char *buf, uint16_t cap)
{
    SetupSnapshot s;
    s.fc = FcState::Supported;
    s.variant = v;
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, cap) > 0);
}

} // namespace

static void the_snapshot_identifies_the_attached_family()
{
    static char buf[kSnapshotJsonBytes];
    serialise(FcVariant::Betaflight, buf, sizeof buf);
    TEST_ASSERT_TRUE(has(buf, "\"variant\":\"Betaflight\""));
    serialise(FcVariant::Inav, buf, sizeof buf);
    TEST_ASSERT_TRUE(has(buf, "\"variant\":\"INAV\""));
    serialise(FcVariant::Other, buf, sizeof buf);
    TEST_ASSERT_TRUE(has(buf, "\"variant\":\"Other\""));
}

static void the_snapshot_names_no_element_in_any_language()
{
    static char buf[kSnapshotJsonBytes];
    const FcVariant all[] = {FcVariant::Unknown, FcVariant::Betaflight, FcVariant::Inav, FcVariant::Other};
    for (FcVariant v : all)
    {
        serialise(v, buf, sizeof buf);
        TEST_ASSERT_FALSE(has(buf, "osdElement"));
        TEST_ASSERT_FALSE(has(buf, "Custom"));
    }
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(the_snapshot_identifies_the_attached_family);
    RUN_TEST(the_snapshot_names_no_element_in_any_language);
    return UNITY_END();
}
