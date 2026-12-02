// Stored handles that fail at the open mark their slot whether or not the discovery after them brings a link up.

#include <unity.h>

#include "CameraLink.h"
#include "StoredHandles.h"

void setUp() {}
void tearDown() {}

namespace
{

using Opened = StoredHandles::Opened;

// Connecting, with the camera task dialling the attempt the connect was posted under.
void connecting(CameraLink &link)
{
    link.begin();
    link.connecting();
    link.dial(link.attempt());
}

} // namespace

void a_failed_dial_carries_how_it_opened()
{
    CameraLink link;
    connecting(link);
    link.dialFailed((uint8_t)Opened::Replaced);
    link.pump();
    CameraLinkEvent ev;
    TEST_ASSERT_TRUE(link.takeEvent(ev));
    TEST_ASSERT_TRUE(ev == CameraLinkEvent::Failed);
    TEST_ASSERT_FALSE(link.takeUp());
    TEST_ASSERT_EQUAL_UINT8((uint8_t)Opened::Replaced, link.takeFailedOpen());
}

void it_is_said_once()
{
    CameraLink link;
    connecting(link);
    link.dialFailed((uint8_t)Opened::Replaced);
    link.pump();
    (void)link.takeFailedOpen();
    TEST_ASSERT_EQUAL_UINT8((uint8_t)Opened::Discovered, link.takeFailedOpen());
}

void a_loss_after_the_up_says_nothing_of_the_handles()
{
    CameraLink link;
    connecting(link);
    TEST_ASSERT_TRUE(link.adopt((uint8_t)Opened::Replaced));
    link.drop(CameraLinkEvent::Lost);
    link.pump();
    TEST_ASSERT_EQUAL_UINT8((uint8_t)Opened::Discovered, link.takeFailedOpen());
}

void a_stale_failure_says_nothing()
{
    CameraLink link;
    connecting(link);
    link.disconnect();
    link.dialFailed((uint8_t)Opened::Replaced);
    link.connecting();
    link.pump();
    TEST_ASSERT_EQUAL_UINT8((uint8_t)Opened::Discovered, link.takeFailedOpen());
}

void handles_replaced_without_an_up_are_not_offered_again()
{
    StoredHandles t;
    t.dialling(3);
    t.opened(Opened::Replaced);
    TEST_ASSERT_FALSE(t.offers(3));
    TEST_ASSERT_TRUE(t.offers(2));
}

void handles_that_opened_or_were_never_tried_stay_offered()
{
    StoredHandles t;
    t.dialling(3);
    t.opened(Opened::Stored);
    t.opened(Opened::Discovered);
    TEST_ASSERT_TRUE(t.offers(3));
}

void a_heard_link_is_not_rediscovered_but_a_failed_handshake_marks_its_slot()
{
    StoredHandles t;
    t.dialling(3);
    t.up(1000, Opened::Stored);
    t.heard();
    TEST_ASSERT_FALSE(t.rediscoverDue(1000 + StoredHandles::kAnswerMs));
    TEST_ASSERT_TRUE(t.offers(3));
    t.handshakeFailed();
    TEST_ASSERT_FALSE(t.offers(3));
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(a_failed_dial_carries_how_it_opened);
    RUN_TEST(it_is_said_once);
    RUN_TEST(a_loss_after_the_up_says_nothing_of_the_handles);
    RUN_TEST(a_stale_failure_says_nothing);
    RUN_TEST(handles_replaced_without_an_up_are_not_offered_again);
    RUN_TEST(handles_that_opened_or_were_never_tried_stay_offered);
    RUN_TEST(a_heard_link_is_not_rediscovered_but_a_failed_handshake_marks_its_slot);
    return UNITY_END();
}
