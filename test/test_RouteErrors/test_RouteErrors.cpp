// What the bridge sends the page is identifiers, never words: the errors a
// route answers itself, and a paired camera whose model this image has no row
// for. The page words both.

#include <string.h>
#include <unity.h>

#include "SetupRequest.h"
#include "SetupSnapshot.h"
#include "SnapshotJson.h"

void setUp() {}
void tearDown() {}

// The names the page's ROUTE_ERROR and CAM_REASON are keyed by.
static void each_route_error_is_sent_by_its_name()
{
    TEST_ASSERT_EQUAL_STRING("Busy", routeErrorName(RouteError::Busy));
    TEST_ASSERT_EQUAL_STRING("BadField", routeErrorName(RouteError::BadField));
    TEST_ASSERT_EQUAL_STRING("IncompleteForm", routeErrorName(RouteError::IncompleteForm));
    TEST_ASSERT_EQUAL_STRING("NotPublished", routeErrorName(RouteError::NotPublished));
    TEST_ASSERT_EQUAL_STRING("NoMemory", routeErrorName(RouteError::NoMemory));
    // An error added after the last is named here too.
    const uint8_t past = static_cast<uint8_t>(RouteError::NoMemory) + 1;
    TEST_ASSERT_EQUAL_STRING("?", routeErrorName(static_cast<RouteError>(past)));
}

static void a_model_without_a_row_is_sent_as_no_name()
{
    static SetupSnapshot s;
    s.cameraRowCount = 3;
    s.cameraRows[0].model = CameraModel::GoPro;
    s.cameraRows[1].model = CameraModel::Unknown;
    // A byte a newer image stored, past this image's table.
    s.cameraRows[2].model = static_cast<CameraModel>(200);
    s.haveActive = true;
    s.active.model = static_cast<CameraModel>(200);
    static char buf[kSnapshotJsonBytes];
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"model\":\"GoPro HERO12 Black\""));
    TEST_ASSERT_NULL(strstr(buf, "\"model\":\"Unknown\""));
    const char *list = strstr(buf, "\"list\":");
    TEST_ASSERT_NOT_NULL(list);
    const char *active = strstr(buf, "\"active\":");
    TEST_ASSERT_NOT_NULL(active);
    TEST_ASSERT_NOT_NULL(strstr(active, "\"model\":\"\""));
    TEST_ASSERT_NOT_NULL(strstr(list, "\"model\":\"\""));
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(each_route_error_is_sent_by_its_name);
    RUN_TEST(a_model_without_a_row_is_sent_as_no_name);
    return UNITY_END();
}
