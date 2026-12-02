// The GoPro MISSION 1 Pro is driven to Video and Photo only. Burst stays a
// mode the camera offers, so the card notes it and its Selector region is
// dead, not a lost press.

#include <unity.h>

#include "CameraActions.h"
#include "CameraProfile.h"

void setUp() {}
void tearDown() {}

static void the_mission_offers_three_modes_and_drives_two()
{
    const CameraProfile &m = cameraProfileFor(CameraModel::Mission1Pro);
    TEST_ASSERT_EQUAL_UINT16(kCameraCanonicalModeMask, m.supportedModes);
    TEST_ASSERT_EQUAL_UINT16_MESSAGE(cameraModeBit(CameraMode::Burst), cameraModesLacked(CameraModel::Mission1Pro),
                                     "the camera's card does not note Burst");
}

static void a_burst_region_is_dead_on_the_mission_and_not_a_lost_press()
{
    CameraMode t = CameraMode::Other;
    bool lost = true;
    TEST_ASSERT_FALSE(selectorModeDecision(kCameraCanonicalModeMask, cameraProfileFor(CameraModel::Mission1Pro),
                                           CameraMode::Burst, t, lost));
    TEST_ASSERT_FALSE(lost);
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(the_mission_offers_three_modes_and_drives_two);
    RUN_TEST(a_burst_region_is_dead_on_the_mission_and_not_a_lost_press);
    return UNITY_END();
}
