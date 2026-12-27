#include <string.h>
#include <unity.h>

#include "SetupRequest.h"
#include "SetupSnapshot.h"
#include "SnapshotJson.h"
#include "StreamDrain.h"

void setUp() {}
void tearDown() {}

static void each_route_error_is_sent_by_its_name()
{
    TEST_ASSERT_EQUAL_STRING("Busy", routeErrorName(RouteError::Busy));
    TEST_ASSERT_EQUAL_STRING("BadField", routeErrorName(RouteError::BadField));
    TEST_ASSERT_EQUAL_STRING("IncompleteForm", routeErrorName(RouteError::IncompleteForm));
    TEST_ASSERT_EQUAL_STRING("NotPublished", routeErrorName(RouteError::NotPublished));
    TEST_ASSERT_EQUAL_STRING("NoMemory", routeErrorName(RouteError::NoMemory));
    TEST_ASSERT_EQUAL_STRING("Stopped", routeErrorName(RouteError::Stopped));
    const uint8_t past = static_cast<uint8_t>(RouteError::Stopped) + 1;
    TEST_ASSERT_EQUAL_STRING("?", routeErrorName(static_cast<RouteError>(past)));
}

static void the_closed_notice_names_stopped()
{
    TEST_ASSERT_EQUAL_STRING("event: closed\ndata: Stopped\n\n", kClosedNotice);
}

static void a_model_without_a_row_is_sent_as_no_name()
{
    static SetupSnapshot s;
    s.cameraRowCount = 3;
    s.cameraRows[0].model = CameraModel::GoPro;
    s.cameraRows[1].model = CameraModel::Unknown;
    s.cameraRows[2].model = static_cast<CameraModel>(200);
    s.haveActive = true;
    s.active.model = static_cast<CameraModel>(200);
    static char buf[kSnapshotJsonBytes];
    TEST_ASSERT_TRUE(writeSnapshotJson(s, buf, sizeof buf) > 0);
    const char *list = strstr(buf, "\"list\":");
    TEST_ASSERT_NOT_NULL(list);
    const char *active = strstr(buf, "\"active\":");
    TEST_ASSERT_NOT_NULL(active);
    TEST_ASSERT_NOT_NULL(strstr(active, "\"model\":0,"));
    TEST_ASSERT_NOT_NULL(strstr(list, "{\"slot\":0,\"name\":\"\",\"osdName\":\"\",\"model\":1,"));
    TEST_ASSERT_NOT_NULL(strstr(list, "},{\"slot\":0,\"name\":\"\",\"osdName\":\"\",\"model\":0,"));
    TEST_ASSERT_NULL(strstr(buf, "\"model\":200"));
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(each_route_error_is_sent_by_its_name);
    RUN_TEST(the_closed_notice_names_stopped);
    RUN_TEST(a_model_without_a_row_is_sent_as_no_name);
    return UNITY_END();
}
