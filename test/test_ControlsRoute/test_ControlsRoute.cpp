// The controls' routing gate: RUN or a live Setup (an active camera and no
// Identify running, the controls always following the saved configuration),
// the FC's permission for camera control, and the camera function being on,
// each a term on its own. The arguments are run, setupLive, fcPermitted,
// cameraOn.

#include <unity.h>

#include "ControlRoute.h"

void setUp() {}
void tearDown() {}

static void run_routes_with_the_fc_permitting_and_the_function_on()
{
    TEST_ASSERT_TRUE(controlsRouteOpen(true, false, true, true));
}

static void setup_routes_only_while_it_is_live()
{
    TEST_ASSERT_TRUE(controlsRouteOpen(false, true, true, true));
    TEST_ASSERT_FALSE(controlsRouteOpen(false, false, true, true));
}

static void an_fc_that_does_not_permit_closes_both_routes()
{
    TEST_ASSERT_FALSE(controlsRouteOpen(true, false, false, true));
    TEST_ASSERT_FALSE(controlsRouteOpen(false, true, false, true));
}

static void the_camera_function_off_closes_both_routes()
{
    TEST_ASSERT_FALSE(controlsRouteOpen(true, false, true, false));
    TEST_ASSERT_FALSE(controlsRouteOpen(false, true, true, false));
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(run_routes_with_the_fc_permitting_and_the_function_on);
    RUN_TEST(setup_routes_only_while_it_is_live);
    RUN_TEST(an_fc_that_does_not_permit_closes_both_routes);
    RUN_TEST(the_camera_function_off_closes_both_routes);
    return UNITY_END();
}
