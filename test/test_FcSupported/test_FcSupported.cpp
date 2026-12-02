// The families with a supported line, derived from their floors
// below the page and carried in the snapshot, so the page lists none of its own.
// They travel as identifiers; the page joins them in its own language.

#include <string.h>
#include <unity.h>

#include "SetupSnapshot.h"
#include "SnapshotJson.h"

void setUp() {}
void tearDown() {}

static void the_snapshot_lists_the_supported_families()
{
    static char buf[kSnapshotJsonBytes];
    SetupSnapshot s;
    s.floors = kStandaloneFcFloors;
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"fcSupported\":[\"Betaflight\",\"INAV\"]"));
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(the_snapshot_lists_the_supported_families);
    return UNITY_END();
}
