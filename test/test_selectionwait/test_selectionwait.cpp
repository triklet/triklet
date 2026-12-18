#include <unity.h>

#include "WakeRig.h"

void setUp()
{
    resetReadiness();
}
void tearDown() {}

void the_top_camera_heard_awake_ends_the_listening_at_once()
{
    Rig r;
    const uint8_t a = r.pair(kAction6);
    r.pair(kGoPro);
    r.start();
    const uint32_t took = r.listen(bit(a));
    TEST_ASSERT_TRUE(took < 1000);
    r.pass();
    TEST_ASSERT_EQUAL_UINT8(a, r.ac.activeSlot());
    TEST_ASSERT_TRUE(r.ac.connected());
}

void an_awake_reading_ends_it_for_a_readable_model()
{
    Rig r;
    const uint8_t gp = r.pair(kGoPro);
    r.pair(kAction6);
    gReady[gp] = CameraReadiness::Awake;
    r.start();
    TEST_ASSERT_TRUE(r.listen(bit(gp)) < 1000);
}

void a_reading_still_to_come_does_not_end_it()
{
    Rig r;
    const uint8_t gp = r.pair(kGoPro);
    r.pair(kAction6);
    r.start();
    TEST_ASSERT_TRUE(r.listen(bit(gp)) >= kBoot);
    TEST_ASSERT_EQUAL_UINT8(gp, r.ac.activeSlot());
}

void an_unheard_camera_above_keeps_it_open()
{
    Rig r;
    r.pair(kGoPro);
    const uint8_t a = r.pair(kAction6);
    r.start();
    TEST_ASSERT_TRUE(r.listen(bit(a)) >= kBoot);
}

void a_camera_heard_asleep_above_does_not()
{
    Rig r;
    const uint8_t gp = r.pair(kGoPro);
    const uint8_t a = r.pair(kAction6);
    gReady[gp] = CameraReadiness::Asleep;
    r.start();
    TEST_ASSERT_TRUE(r.listen(bit(gp) | bit(a)) < 1000);
    r.pass();
    TEST_ASSERT_EQUAL_UINT8(a, r.ac.activeSlot());
}

void a_camera_heard_awake_is_chosen_with_no_wake_before_it()
{
    Rig r;
    const uint8_t a = r.pair(kAction6);
    const uint8_t gp = r.pair(kGoPro);
    gReady[gp] = CameraReadiness::Awake;
    r.start();
    r.listen(bit(gp));
    TEST_ASSERT_EQUAL_UINT8(0, r.rsdk.wakes);
    r.pass();
    TEST_ASSERT_EQUAL_UINT8(gp, r.ac.activeSlot());
    TEST_ASSERT_TRUE(r.ac.connected());
    TEST_ASSERT_EQUAL_UINT8(1, r.rsdk.wakes);
    TEST_ASSERT_TRUE(r.rsdk.wokenAt[0] >= r.gopro.connectAt);
    r.pass(1000);
    r.hear(a);
    r.runFor(5000);
    TEST_ASSERT_TRUE(r.set.detected(*r.set.bySlot(a)));
    TEST_ASSERT_TRUE(r.set.wokenByBridge(*r.set.bySlot(a)));
    TEST_ASSERT_EQUAL_UINT8(gp, r.ac.activeSlot());
}

static void waitingOnTheWake(Rig &r, uint8_t &a, uint8_t &gp)
{
    a = r.pair(kAction6);
    gp = r.pair(kGoPro);
    gReady[gp] = CameraReadiness::Asleep;
    r.start();
    r.listen(bit(gp));
    r.pass();
}

void with_none_awake_the_selection_waits_for_the_wake()
{
    Rig r;
    uint8_t a, gp;
    waitingOnTheWake(r, a, gp);
    TEST_ASSERT_EQUAL_UINT8(1, r.rsdk.wakes);
    TEST_ASSERT_EQUAL_UINT8(a, r.rsdk.woken[0]);
    TEST_ASSERT_EQUAL_UINT8(0, r.ac.activeSlot());
    r.runFor(1000);
    TEST_ASSERT_EQUAL_UINT8(0, r.ac.activeSlot());
    TEST_ASSERT_EQUAL_UINT32(0, r.gopro.connects);
    r.hear(a);
    r.runFor(500);
    TEST_ASSERT_EQUAL_UINT8(a, r.ac.activeSlot());
    TEST_ASSERT_TRUE(r.ac.connected());
    TEST_ASSERT_EQUAL_UINT32(0, r.gopro.connects);
}

void an_unanswered_wake_is_absent_after_t_wake()
{
    Rig r;
    uint8_t a, gp;
    waitingOnTheWake(r, a, gp);
    TEST_ASSERT_EQUAL_UINT8(1, r.rsdk.wakes);
    const uint32_t woke = r.rsdk.wokenAt[0];
    while (r.now - woke < kWakeAnswer - 100)
    {
        r.pass(100);
        TEST_ASSERT_EQUAL_UINT8(0, r.ac.activeSlot());
    }
    r.runFor(300);
    TEST_ASSERT_EQUAL_UINT8(gp, r.ac.activeSlot());
    TEST_ASSERT_TRUE(r.ac.connected());
}

void heard_awake_during_the_wait_is_chosen_at_once()
{
    Rig r;
    r.pair(kAction6);
    const uint8_t g1 = r.pair(kGoPro);
    const uint8_t g2 = r.pair(kGoPro);
    gReady[g1] = CameraReadiness::Asleep;
    r.start();
    r.listen(bit(g1));
    r.pass();
    TEST_ASSERT_EQUAL_UINT8(0, r.ac.activeSlot());
    gReady[g2] = CameraReadiness::Awake;
    r.hear(g2);
    r.pass();
    TEST_ASSERT_EQUAL_UINT8(g2, r.ac.activeSlot());
}

void a_camera_below_the_choice_is_woken_after_it()
{
    Rig r;
    const uint8_t gp = r.pair(kGoPro);
    const uint8_t a = r.pair(kAction6);
    gReady[gp] = CameraReadiness::Asleep;
    r.start();
    r.listen(bit(gp));
    r.pass();
    TEST_ASSERT_EQUAL_UINT8(gp, r.ac.activeSlot());
    TEST_ASSERT_EQUAL_UINT8(1, r.rsdk.wakes);
    TEST_ASSERT_EQUAL_UINT8(a, r.rsdk.woken[0]);
    TEST_ASSERT_TRUE(r.rsdk.wokenAt[0] >= r.gopro.connectAt);
}

void the_waits_wakes_go_one_at_a_time_from_the_top()
{
    Rig r;
    const uint8_t a = r.pair(kAction6);
    const uint8_t b = r.pair(kAction6);
    r.start();
    r.listen(0);
    r.pass();
    TEST_ASSERT_EQUAL_UINT8(1, r.rsdk.wakes);
    TEST_ASSERT_EQUAL_UINT8(a, r.rsdk.woken[0]);
    r.runFor(kWakeBroadcastMs + 100);
    TEST_ASSERT_EQUAL_UINT8(2, r.rsdk.wakes);
    TEST_ASSERT_EQUAL_UINT8(b, r.rsdk.woken[1]);
    r.hear(b);
    r.pass();
    TEST_ASSERT_EQUAL_UINT8(0, r.ac.activeSlot());
    r.hear(a);
    r.pass();
    TEST_ASSERT_EQUAL_UINT8(a, r.ac.activeSlot());
}

void a_record_press_does_not_end_the_wait()
{
    Rig r(true);
    uint8_t a, gp;
    waitingOnTheWake(r, a, gp);
    TEST_ASSERT_FALSE(r.ac.wakeForRecord(r.now));
    r.pass();
    TEST_ASSERT_EQUAL_UINT8(0, r.ac.activeSlot());
}

void lazy_ranks_and_waits_the_same_and_stands_by()
{
    Rig r(true);
    uint8_t a, gp;
    waitingOnTheWake(r, a, gp);
    TEST_ASSERT_EQUAL_UINT8(1, r.rsdk.wakes);
    TEST_ASSERT_EQUAL_UINT8(0, r.ac.activeSlot());
    r.answers(a);
    TEST_ASSERT_EQUAL_UINT8(a, r.ac.activeSlot());
    r.runFor(5000);
    TEST_ASSERT_TRUE(r.ac.lazyState() == LS::Standby);
    TEST_ASSERT_EQUAL_UINT32(0, r.rsdk.connects);
    TEST_ASSERT_EQUAL_UINT32(0, r.gopro.connects);
}

void lazy_heard_again_after_falling_silent_connects()
{
    Rig r(true);
    const uint8_t a = r.pair(kAction6);
    r.start();
    r.listen(0);
    r.answers(a);
    TEST_ASSERT_EQUAL_UINT8(a, r.ac.activeSlot());
    r.runFor(16000);
    TEST_ASSERT_TRUE(r.ac.lazyState() == LS::Standby);
    TEST_ASSERT_EQUAL_UINT32(0, r.rsdk.connects);
    r.hear(a);
    r.runFor(500);
    TEST_ASSERT_TRUE(r.ac.connected());
    TEST_ASSERT_FALSE(r.rsdk.lastWakeFirst);
}

void lazy_a_camera_the_pilot_woke_connects_at_once()
{
    Rig r(true);
    const uint8_t a = r.pair(kAction6);
    r.pair(kGoPro);
    r.start();
    r.listen(bit(a));
    r.pass();
    TEST_ASSERT_EQUAL_UINT8(a, r.ac.activeSlot());
    TEST_ASSERT_TRUE(r.ac.connected());
    TEST_ASSERT_EQUAL_UINT8(0, r.rsdk.wakes);
}

void lazy_switched_back_to_heard_awake_connects()
{
    Rig r(true);
    uint8_t a, gp;
    waitingOnTheWake(r, a, gp);
    r.answers(a);
    TEST_ASSERT_TRUE(r.ac.lazyState() == LS::Standby);
    TEST_ASSERT_TRUE(r.ac.wakeForRecord(r.now));
    r.pass();
    r.pass();
    TEST_ASSERT_TRUE(r.ac.connected());
    r.ac.switchCamera(r.now);
    r.pass();
    TEST_ASSERT_EQUAL_UINT8(gp, r.ac.activeSlot());
    r.ac.switchCamera(r.now);
    TEST_ASSERT_EQUAL_UINT8(a, r.ac.activeSlot());
    r.hear(a);
    r.pass();
    r.pass();
    TEST_ASSERT_TRUE(r.ac.connected());
    TEST_ASSERT_EQUAL_UINT32(2, r.rsdk.connects);
    TEST_ASSERT_FALSE(r.rsdk.lastWakeFirst);
}

void lazy_switched_to_a_camera_woken_beside_the_link_connects()
{
    Rig r(true);
    const uint8_t gp = r.pair(kGoPro);
    const uint8_t a = r.pair(kAction6);
    gReady[gp] = CameraReadiness::Awake;
    r.start();
    r.listen(bit(gp));
    r.pass();
    TEST_ASSERT_EQUAL_UINT8(gp, r.ac.activeSlot());
    TEST_ASSERT_TRUE(r.ac.connected());
    TEST_ASSERT_EQUAL_UINT8(1, r.rsdk.wakes);
    r.answers(a);
    r.ac.switchCamera(r.now);
    TEST_ASSERT_EQUAL_UINT8(a, r.ac.activeSlot());
    r.pass();
    r.pass();
    TEST_ASSERT_TRUE(r.ac.connected());
    TEST_ASSERT_EQUAL_UINT32(1, r.rsdk.connects);
    TEST_ASSERT_FALSE(r.rsdk.lastWakeFirst);
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(the_top_camera_heard_awake_ends_the_listening_at_once);
    RUN_TEST(an_awake_reading_ends_it_for_a_readable_model);
    RUN_TEST(a_reading_still_to_come_does_not_end_it);
    RUN_TEST(an_unheard_camera_above_keeps_it_open);
    RUN_TEST(a_camera_heard_asleep_above_does_not);
    RUN_TEST(a_camera_heard_awake_is_chosen_with_no_wake_before_it);
    RUN_TEST(with_none_awake_the_selection_waits_for_the_wake);
    RUN_TEST(an_unanswered_wake_is_absent_after_t_wake);
    RUN_TEST(heard_awake_during_the_wait_is_chosen_at_once);
    RUN_TEST(a_camera_below_the_choice_is_woken_after_it);
    RUN_TEST(the_waits_wakes_go_one_at_a_time_from_the_top);
    RUN_TEST(a_record_press_does_not_end_the_wait);
    RUN_TEST(lazy_ranks_and_waits_the_same_and_stands_by);
    RUN_TEST(lazy_heard_again_after_falling_silent_connects);
    RUN_TEST(lazy_a_camera_the_pilot_woke_connects_at_once);
    RUN_TEST(lazy_switched_back_to_heard_awake_connects);
    RUN_TEST(lazy_switched_to_a_camera_woken_beside_the_link_connects);
    return UNITY_END();
}
