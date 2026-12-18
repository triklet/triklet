#include <unity.h>

#include "WakeRig.h"

void setUp()
{
    resetReadiness();
}
void tearDown() {}

void only_rsdk_wakes_by_broadcast()
{
    TEST_ASSERT_TRUE(wakesByBroadcast(kAction6));
    TEST_ASSERT_FALSE(wakesByBroadcast(kGoPro));
    TEST_ASSERT_FALSE(wakesByBroadcast(CameraModel::OsmoNano));
    TEST_ASSERT_FALSE(wakesByBroadcast(CameraModel::Mission1Pro));
    TEST_ASSERT_FALSE(wakesByBroadcast(CameraModel::Unknown));
}

void the_round_wakes_an_unheard_camera_beside_the_link()
{
    Rig r(false);
    const uint8_t gp = r.pair(kGoPro);
    const uint8_t a6 = r.pair(kAction6);
    r.boot(1u << (gp - 1));
    TEST_ASSERT_EQUAL_UINT8(gp, r.ac.activeSlot());
    TEST_ASSERT_TRUE(r.ac.connected());
    TEST_ASSERT_EQUAL_UINT8(1, r.rsdk.wakes);
    TEST_ASSERT_EQUAL_UINT8(a6, r.rsdk.woken[0]);
    TEST_ASSERT_EQUAL_UINT32(1, r.gopro.connects);
    TEST_ASSERT_FALSE(r.gopro.lastWakeFirst);
}

void the_round_begins_after_the_selection()
{
    Rig r(false);
    const uint8_t gp = r.pair(kGoPro);
    r.pair(kAction6);
    r.ac.begin();
    r.pass();
    r.hear(gp);
    while (r.ac.listening())
    {
        TEST_ASSERT_EQUAL_UINT8(0, r.rsdk.wakes);
        r.pass(100);
    }
    TEST_ASSERT_EQUAL_UINT8(gp, r.ac.activeSlot());
    TEST_ASSERT_EQUAL_UINT8(0, r.rsdk.wakes);
    r.pass();
    TEST_ASSERT_EQUAL_UINT8(1, r.rsdk.wakes);
}

void a_camera_woken_by_connecting_is_sent_nothing()
{
    Rig r(false);
    const uint8_t gp = r.pair(kGoPro);
    r.pair(kGoPro);
    r.pair(CameraModel::OsmoNano);
    r.boot(1u << (gp - 1));
    r.runFor(20000);
    TEST_ASSERT_EQUAL_UINT8(0, r.gopro.wakes);
    TEST_ASSERT_EQUAL_UINT8(0, r.rsdk.wakes);
}

void one_at_a_time_in_priority_order_once_per_power_up()
{
    Rig r(false);
    const uint8_t gp = r.pair(kGoPro);
    const uint8_t a = r.pair(kAction6);
    const uint8_t b = r.pair(kAction6);
    const uint8_t order[2] = {b, a};
    const uint8_t priority[3] = {gp, b, a};
    TEST_ASSERT_TRUE(r.set.setOrder(priority, 3));
    r.boot(1u << (gp - 1));
    r.runFor(kWindow);
    TEST_ASSERT_EQUAL_UINT8(2, r.rsdk.wakes);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(order, r.rsdk.woken, 2);
    TEST_ASSERT_TRUE(r.rsdk.wokenAt[1] - r.rsdk.wokenAt[0] >= kWakeBroadcastMs);
    r.runFor(60000);
    TEST_ASSERT_EQUAL_UINT8(2, r.rsdk.wakes);
}

void heard_is_judged_at_the_cameras_turn()
{
    Rig r(false);
    const uint8_t gp = r.pair(kGoPro);
    const uint8_t a = r.pair(kAction6);
    const uint8_t b = r.pair(kAction6);
    r.boot(1u << (gp - 1));
    TEST_ASSERT_EQUAL_UINT8(1, r.rsdk.wakes);
    TEST_ASSERT_EQUAL_UINT8(a, r.rsdk.woken[0]);
    r.hear(b);
    r.pass();
    TEST_ASSERT_TRUE(r.set.detected(*r.set.bySlot(b)));
    r.runFor(kWindow);
    TEST_ASSERT_EQUAL_UINT8(1, r.rsdk.wakes);
}

void every_broadcast_ends_inside_the_window()
{
    Rig r(false);
    const uint8_t gp = r.pair(kGoPro);
    for (uint8_t i = 0; i < 7; i++)
        r.pair(kAction6);
    r.boot(1u << (gp - 1));
    r.runFor(kWindow);
    TEST_ASSERT_EQUAL_UINT8(6, r.rsdk.wakes);
    const uint32_t opened = 1010;
    TEST_ASSERT_TRUE(r.rsdk.wokenAt[5] + kWakeBroadcastMs <= opened + kWindow);
}

void with_none_selected_the_first_woken_and_heard_is_selected()
{
    Rig r(false);
    const uint8_t a = r.pair(kAction6);
    r.boot(0);
    TEST_ASSERT_EQUAL_UINT8(0, r.ac.activeSlot());
    TEST_ASSERT_EQUAL_UINT8(1, r.rsdk.wakes);
    r.pass(1000);
    r.hear(a);
    r.runFor(6000);
    TEST_ASSERT_EQUAL_UINT8(a, r.ac.activeSlot());
    TEST_ASSERT_TRUE(r.ac.connected());
    TEST_ASSERT_EQUAL_UINT32(0, r.rsdk.wokenFirst);
}

void a_lost_link_carries_one_wake_and_retries_only_listen()
{
    Rig r(false);
    const uint8_t a = r.pair(kAction6);
    r.pair(kGoPro);
    r.boot(1u << (a - 1));
    TEST_ASSERT_EQUAL_UINT8(a, r.ac.activeSlot());
    TEST_ASSERT_TRUE(r.ac.connected());
    TEST_ASSERT_EQUAL_UINT32(0, r.rsdk.wokenFirst);
    r.rsdk.present[a] = false;
    r.rsdk.loseConnection();
    r.runFor(3000);
    TEST_ASSERT_EQUAL_UINT32(1, r.rsdk.wokenFirst);
    const uint32_t dials = r.rsdk.connects;
    r.runFor(30000);
    TEST_ASSERT_TRUE(r.rsdk.connects > dials);
    TEST_ASSERT_EQUAL_UINT32(1, r.rsdk.wokenFirst);
}

void a_lost_link_heard_again_needs_no_wake()
{
    Rig r(false);
    const uint8_t a = r.pair(kAction6);
    r.pair(kGoPro);
    r.boot(1u << (a - 1));
    r.rsdk.present[a] = false;
    r.rsdk.loseConnection();
    r.pass();
    r.pass();
    r.hear(a);
    r.rsdk.present[a] = true;
    r.runFor(3000);
    TEST_ASSERT_TRUE(r.ac.connected());
    TEST_ASSERT_EQUAL_UINT32(0, r.rsdk.wokenFirst);
}

void a_gopro_lost_link_is_redialled_as_before()
{
    Rig r(false);
    const uint8_t gp = r.pair(kGoPro);
    r.pair(kAction6);
    r.boot(1u << (gp - 1));
    r.gopro.loseConnection();
    r.runFor(3000);
    TEST_ASSERT_TRUE(r.ac.connected());
    TEST_ASSERT_EQUAL_UINT32(0, r.gopro.wokenFirst);
}

void switching_onto_a_silent_camera_wakes_it()
{
    Rig r(false);
    const uint8_t gp = r.pair(kGoPro);
    const uint8_t a = r.pair(kAction6);
    r.boot((1u << (gp - 1)) | (1u << (a - 1)));
    TEST_ASSERT_EQUAL_UINT8(gp, r.ac.activeSlot());
    r.runFor(16000);
    r.ac.switchCamera(r.now);
    TEST_ASSERT_EQUAL_UINT8(a, r.ac.activeSlot());
    TEST_ASSERT_EQUAL_UINT32(1, r.rsdk.wokenFirst);
}

void switching_onto_a_camera_just_heard_does_not_wake_it()
{
    Rig r(false);
    const uint8_t gp = r.pair(kGoPro);
    const uint8_t a = r.pair(kAction6);
    r.boot((1u << (gp - 1)) | (1u << (a - 1)));
    r.ac.switchCamera(r.now);
    TEST_ASSERT_EQUAL_UINT8(a, r.ac.activeSlot());
    TEST_ASSERT_EQUAL_UINT32(1, r.rsdk.connects);
    TEST_ASSERT_EQUAL_UINT32(0, r.rsdk.wokenFirst);
}

void a_wake_dial_waits_for_the_broadcast_in_the_air()
{
    Rig r(false);
    const uint8_t a = r.pair(kAction6);
    const uint8_t b = r.pair(kAction6);
    r.boot(1u << (a - 1));
    TEST_ASSERT_EQUAL_UINT8(a, r.ac.activeSlot());
    TEST_ASSERT_EQUAL_UINT8(1, r.rsdk.wakes);
    TEST_ASSERT_EQUAL_UINT8(b, r.rsdk.woken[0]);
    const uint32_t roundAt = r.rsdk.wokenAt[0];
    r.rsdk.loseConnection();
    r.rsdk.present[a] = false;
    r.pass();
    TEST_ASSERT_EQUAL_UINT32(0, r.rsdk.wokenFirst);
    r.runFor(kWakeBroadcastMs);
    TEST_ASSERT_EQUAL_UINT32(1, r.rsdk.wokenFirst);
    TEST_ASSERT_TRUE(r.rsdk.connectAt - roundAt >= kWakeBroadcastMs);
}

void lazy_the_round_wakes_and_the_camera_stands_by()
{
    Rig r(true);
    const uint8_t a = r.pair(kAction6);
    r.boot(0);
    TEST_ASSERT_EQUAL_UINT8(1, r.rsdk.wakes);
    TEST_ASSERT_FALSE(r.set.detected(*r.set.bySlot(a)));
    r.answers(a);
    TEST_ASSERT_TRUE(r.set.detected(*r.set.bySlot(a)));
    TEST_ASSERT_EQUAL_UINT8(a, r.ac.activeSlot());
    r.runFor(10000);
    TEST_ASSERT_TRUE(r.ac.lazyState() == LS::Standby);
    TEST_ASSERT_EQUAL_UINT32(0, r.rsdk.connects);
}

void lazy_a_gopro_unheard_does_not_join()
{
    Rig r(true);
    const uint8_t a = r.pair(kAction6);
    const uint8_t gp = r.pair(kGoPro);
    r.boot(1u << (a - 1));
    TEST_ASSERT_FALSE(r.set.detected(*r.set.bySlot(gp)));
}

void lazy_a_camera_heard_awake_is_chosen_over_one_to_wake()
{
    Rig r(true);
    r.pair(kAction6);
    const uint8_t gp = r.pair(kGoPro);
    r.boot(1u << (gp - 1));
    TEST_ASSERT_EQUAL_UINT8(gp, r.ac.activeSlot());
}

static uint8_t wokenAndAsleepAgain(Rig &r)
{
    const uint8_t a = r.pair(kAction6);
    r.boot(0);
    r.answers(a);
    TEST_ASSERT_EQUAL_UINT8(a, r.ac.activeSlot());
    r.runFor(16000);
    TEST_ASSERT_TRUE(r.ac.lazyState() == LS::Standby);
    return a;
}

void lazy_a_record_press_wakes_and_connects()
{
    Rig r(true);
    const uint8_t a = wokenAndAsleepAgain(r);
    TEST_ASSERT_TRUE(r.ac.wakeForRecord(r.now));
    r.pass();
    TEST_ASSERT_EQUAL_UINT32(1, r.rsdk.connects);
    TEST_ASSERT_TRUE(r.rsdk.lastWakeFirst);
    r.pass();
    TEST_ASSERT_EQUAL_UINT8(a, r.ac.activeSlot());
    TEST_ASSERT_TRUE(r.ac.connected());
}

void lazy_an_unanswered_wake_reads_offline_until_heard()
{
    Rig r(true);
    const uint8_t a = wokenAndAsleepAgain(r);
    r.rsdk.present[a] = false;
    TEST_ASSERT_TRUE(r.ac.wakeForRecord(r.now));
    r.pass();
    r.pass();
    TEST_ASSERT_TRUE(r.ac.lazyState() == LS::Unheard);
    r.runFor(20000);
    TEST_ASSERT_EQUAL_UINT32(1, r.rsdk.connects);
    r.rsdk.present[a] = true;
    r.hear(a);
    r.runFor(2000);
    TEST_ASSERT_TRUE(r.ac.connected());
    TEST_ASSERT_EQUAL_UINT32(1, r.rsdk.wokenFirst);
}

void lazy_a_lost_link_stands_by()
{
    Rig r(true);
    const uint8_t a = r.pair(kAction6);
    r.pair(kGoPro);
    r.boot(1u << (a - 1));
    TEST_ASSERT_TRUE(r.ac.connected());
    r.rsdk.loseConnection();
    r.runFor(20000);
    TEST_ASSERT_TRUE(r.ac.lazyState() == LS::Standby);
    TEST_ASSERT_EQUAL_UINT32(1, r.rsdk.connects);
    TEST_ASSERT_EQUAL_UINT32(0, r.rsdk.wokenFirst);
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(only_rsdk_wakes_by_broadcast);
    RUN_TEST(the_round_wakes_an_unheard_camera_beside_the_link);
    RUN_TEST(the_round_begins_after_the_selection);
    RUN_TEST(a_camera_woken_by_connecting_is_sent_nothing);
    RUN_TEST(one_at_a_time_in_priority_order_once_per_power_up);
    RUN_TEST(heard_is_judged_at_the_cameras_turn);
    RUN_TEST(every_broadcast_ends_inside_the_window);
    RUN_TEST(with_none_selected_the_first_woken_and_heard_is_selected);
    RUN_TEST(a_lost_link_carries_one_wake_and_retries_only_listen);
    RUN_TEST(a_lost_link_heard_again_needs_no_wake);
    RUN_TEST(a_gopro_lost_link_is_redialled_as_before);
    RUN_TEST(switching_onto_a_silent_camera_wakes_it);
    RUN_TEST(switching_onto_a_camera_just_heard_does_not_wake_it);
    RUN_TEST(a_wake_dial_waits_for_the_broadcast_in_the_air);
    RUN_TEST(lazy_the_round_wakes_and_the_camera_stands_by);
    RUN_TEST(lazy_a_gopro_unheard_does_not_join);
    RUN_TEST(lazy_a_camera_heard_awake_is_chosen_over_one_to_wake);
    RUN_TEST(lazy_a_record_press_wakes_and_connects);
    RUN_TEST(lazy_an_unanswered_wake_reads_offline_until_heard);
    RUN_TEST(lazy_a_lost_link_stands_by);
    return UNITY_END();
}
