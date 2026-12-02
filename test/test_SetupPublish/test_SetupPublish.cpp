// The Setup snapshot's publish policy: 5 Hz while the document changes, a
// request's reply and the next frame agree, and a document whose clocks alone
// moved goes out once a second. The clock is the pass's, passed in.

#include <unity.h>

#include "SnapshotPublish.h"

namespace
{

void the_first_pass_gathers_and_publishes()
{
    SnapshotPublisher p;
    TEST_ASSERT_EQUAL_UINT32(0, p.seq());
    TEST_ASSERT_TRUE(p.due(0, false));
    TEST_ASSERT_TRUE(p.admit(0, 7, false));
    TEST_ASSERT_EQUAL_UINT32(1, p.seq());
}

void every_pass_gathers_until_a_document_is_published()
{
    SnapshotPublisher p;
    TEST_ASSERT_TRUE(p.due(0, false)); // gathered, but the JSON did not fit
    TEST_ASSERT_TRUE(p.due(1, false));
    TEST_ASSERT_TRUE(p.due(2, false));
    TEST_ASSERT_TRUE(p.admit(2, 7, false));
    TEST_ASSERT_FALSE(p.due(3, false));
}

void the_document_is_gathered_at_the_rate()
{
    SnapshotPublisher p;
    TEST_ASSERT_TRUE(p.due(0, false));
    TEST_ASSERT_TRUE(p.admit(0, 7, false));
    TEST_ASSERT_FALSE(p.due(kSnapshotPublishMs - 1, false));
    TEST_ASSERT_TRUE(p.due(kSnapshotPublishMs, false));
    TEST_ASSERT_FALSE(p.due(2 * kSnapshotPublishMs - 1, false));
    TEST_ASSERT_TRUE(p.due(2 * kSnapshotPublishMs, false));
}

void a_request_that_ran_gathers_at_once()
{
    SnapshotPublisher p;
    TEST_ASSERT_TRUE(p.due(0, false));
    TEST_ASSERT_TRUE(p.admit(0, 7, false));
    TEST_ASSERT_TRUE(p.due(1, true));
    TEST_ASSERT_FALSE(p.due(2, false)); // the request's gather restarted the period
    TEST_ASSERT_TRUE(p.due(1 + kSnapshotPublishMs, false));
}

void an_unchanged_document_is_held_for_a_second()
{
    SnapshotPublisher p;
    TEST_ASSERT_TRUE(p.admit(0, 7, false));
    TEST_ASSERT_FALSE(p.admit(kSnapshotPublishMs, 7, false));
    TEST_ASSERT_FALSE(p.admit(kSnapshotUnchangedMs - 1, 7, false));
    TEST_ASSERT_EQUAL_UINT32(1, p.seq());
    TEST_ASSERT_TRUE(p.admit(kSnapshotUnchangedMs, 7, false));
    TEST_ASSERT_EQUAL_UINT32(2, p.seq());
}

void the_hold_is_measured_from_the_last_publication()
{
    SnapshotPublisher p;
    TEST_ASSERT_TRUE(p.admit(0, 7, false));
    TEST_ASSERT_TRUE(p.admit(kSnapshotUnchangedMs, 7, false));
    TEST_ASSERT_FALSE(p.admit(2 * kSnapshotUnchangedMs - 1, 7, false));
    TEST_ASSERT_TRUE(p.admit(2 * kSnapshotUnchangedMs, 7, false));
}

void a_changed_document_goes_out_at_once()
{
    SnapshotPublisher p;
    TEST_ASSERT_TRUE(p.admit(0, 7, false));
    TEST_ASSERT_TRUE(p.admit(kSnapshotPublishMs, 8, false));
    TEST_ASSERT_TRUE(p.admit(2 * kSnapshotPublishMs, 7, false));
    TEST_ASSERT_EQUAL_UINT32(3, p.seq());
}

void a_request_that_ran_publishes_an_unchanged_document()
{
    SnapshotPublisher p;
    TEST_ASSERT_TRUE(p.admit(0, 7, false));
    TEST_ASSERT_TRUE(p.admit(kSnapshotPublishMs, 7, true));
    TEST_ASSERT_EQUAL_UINT32(2, p.seq());
    // The hold runs from the forced publication.
    TEST_ASSERT_FALSE(p.admit(kSnapshotUnchangedMs, 7, false));
    TEST_ASSERT_TRUE(p.admit(kSnapshotPublishMs + kSnapshotUnchangedMs, 7, false));
}

void the_clock_wrapping_does_not_stall_the_rate_or_the_hold()
{
    SnapshotPublisher p;
    const uint32_t before = 0xFFFFFFFFu - 100;
    TEST_ASSERT_TRUE(p.due(before, false));
    TEST_ASSERT_TRUE(p.admit(before, 7, false));
    TEST_ASSERT_FALSE(p.due(before + kSnapshotPublishMs - 1, false));
    TEST_ASSERT_TRUE(p.due(before + kSnapshotPublishMs, false));
    TEST_ASSERT_FALSE(p.admit(before + kSnapshotUnchangedMs - 1, 7, false));
    TEST_ASSERT_TRUE(p.admit(before + kSnapshotUnchangedMs, 7, false));
}

} // namespace

void setUp() {}
void tearDown() {}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(the_first_pass_gathers_and_publishes);
    RUN_TEST(every_pass_gathers_until_a_document_is_published);
    RUN_TEST(the_document_is_gathered_at_the_rate);
    RUN_TEST(a_request_that_ran_gathers_at_once);
    RUN_TEST(an_unchanged_document_is_held_for_a_second);
    RUN_TEST(the_hold_is_measured_from_the_last_publication);
    RUN_TEST(a_changed_document_goes_out_at_once);
    RUN_TEST(a_request_that_ran_publishes_an_unchanged_document);
    RUN_TEST(the_clock_wrapping_does_not_stall_the_rate_or_the_hold);
    return UNITY_END();
}
