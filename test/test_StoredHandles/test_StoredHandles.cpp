// The loop's one mask over stored handles, and the rediscovery it posts to the camera task.

#include <unity.h>

#include "CameraLink.h"
#include "CameraTask.h"
#include "StoredHandles.h"

void setUp() {}
void tearDown() {}

namespace
{

using Opened = StoredHandles::Opened;

// A stored-handle link on slot 3, up at 1000.
StoredHandles storedLink()
{
    StoredHandles t;
    t.dialling(3);
    t.up(1000, Opened::Stored);
    return t;
}

struct RediscoverSession : BleSession
{
    int rediscovered = 0;
    uint8_t attempt = 0;

    void workerStep() override {}
    void doConnect(const CameraOp &) override {}
    void doDisconnect() override {}
    void doRediscover(const CameraOp &op) override
    {
        rediscovered++;
        attempt = op.attempt;
    }
    bool dialOvertaken() const override { return false; }
};

} // namespace

void a_heard_link_keeps_its_slot_offered()
{
    StoredHandles t = storedLink();
    t.heard();
    TEST_ASSERT_FALSE(t.rediscoverDue(1000 + StoredHandles::kAnswerMs));
    t.handshakeFailed();
    TEST_ASSERT_FALSE(t.offers(3));
}

void an_unheard_link_is_rediscovered_once_and_its_slot_not_offered_again()
{
    StoredHandles t = storedLink();
    TEST_ASSERT_FALSE(t.rediscoverDue(1000 + StoredHandles::kAnswerMs - 1));
    TEST_ASSERT_TRUE(t.offers(3));
    TEST_ASSERT_TRUE(t.rediscoverDue(1000 + StoredHandles::kAnswerMs));
    TEST_ASSERT_FALSE(t.offers(3));
    TEST_ASSERT_FALSE(t.rediscoverDue(9000));
    TEST_ASSERT_TRUE(t.offers(2));
}

void a_refused_write_rediscovers_at_once()
{
    StoredHandles t = storedLink();
    t.refused();
    TEST_ASSERT_TRUE(t.rediscoverDue(1001));
    TEST_ASSERT_FALSE(t.offers(3));
}

void a_discovered_link_is_never_watched()
{
    StoredHandles t;
    t.dialling(3);
    t.up(1000, Opened::Discovered);
    t.refused();
    TEST_ASSERT_FALSE(t.rediscoverDue(9000));
    t.handshakeFailed();
    TEST_ASSERT_TRUE(t.offers(3));
}

void handles_replaced_at_the_open_are_not_offered_again()
{
    StoredHandles t;
    t.dialling(3);
    t.up(1000, Opened::Replaced);
    TEST_ASSERT_FALSE(t.offers(3));
    TEST_ASSERT_FALSE(t.rediscoverDue(9000));
}

void the_up_carries_how_the_link_opened()
{
    CameraLink link;
    link.begin();
    link.connecting();
    link.dial(link.attempt());
    TEST_ASSERT_TRUE(link.adopt((uint8_t)Opened::Stored));
    link.pump();
    TEST_ASSERT_TRUE(link.takeUp());
    TEST_ASSERT_EQUAL_UINT8((uint8_t)Opened::Stored, link.opened());
    link.resubscribed();
    link.pump();
    TEST_ASSERT_TRUE(link.takeUp());
    TEST_ASSERT_EQUAL_UINT8((uint8_t)Opened::Discovered, link.opened());
}

void a_slot_with_nothing_kept_starts_clean()
{
    StoredHandles t = storedLink();
    TEST_ASSERT_TRUE(t.rediscoverDue(9000));
    t.forget(3);
    TEST_ASSERT_TRUE(t.offers(3));
}

void a_bind_has_no_slot_and_is_never_watched()
{
    StoredHandles t;
    t.dialling(0);
    t.up(1000, Opened::Stored);
    TEST_ASSERT_FALSE(t.rediscoverDue(9000));
    TEST_ASSERT_TRUE(t.offers(0));
}

void the_camera_task_hands_a_rediscovery_to_its_session()
{
    CameraOps ops;
    ops.begin();
    RediscoverSession s;
    BleSession *sessions[] = {&s};
    CameraOp op = CameraOp::rediscover(7);
    op.session = 0;
    TEST_ASSERT_TRUE(ops.send(op));
    cameraTaskTurn(ops, sessions, 1, 0);
    TEST_ASSERT_EQUAL(1, s.rediscovered);
    TEST_ASSERT_EQUAL_UINT8(7, s.attempt);
    TEST_ASSERT_TRUE(commandOf(op) == CameraCommand::None);
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(a_heard_link_keeps_its_slot_offered);
    RUN_TEST(an_unheard_link_is_rediscovered_once_and_its_slot_not_offered_again);
    RUN_TEST(a_refused_write_rediscovers_at_once);
    RUN_TEST(a_discovered_link_is_never_watched);
    RUN_TEST(handles_replaced_at_the_open_are_not_offered_again);
    RUN_TEST(the_up_carries_how_the_link_opened);
    RUN_TEST(a_slot_with_nothing_kept_starts_clean);
    RUN_TEST(a_bind_has_no_slot_and_is_never_watched);
    RUN_TEST(the_camera_task_hands_a_rediscovery_to_its_session);
    return UNITY_END();
}
