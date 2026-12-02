// FC identification -- the sequence, its ordering, the version floor, the
// variant check, the capability probe and the outcomes -- and the 2.0 s
// identification deadline as Identification decides them, driven directly with
// typed answers; and the MSP post-terminal retry. The same rules over real MSP
// frames -- including a silent FC, a partially answering one, MSP arriving
// late and sustained failure -- are test_fclink's.

#include <unity.h>

#include "Identification.h"
#include "MspRetry.h"

void setUp() {}
void tearDown() {}

namespace
{

// One complete sequence, fed the way FcLink feeds it.
void identify(Identification &id, uint32_t now, const char *fourcc,
              uint8_t major, uint8_t minor, uint8_t patch)
{
    id.beginRequest(now);
    id.onApiVersion(1, 47);
    id.onVariant(fourcc);
    id.onVersion(major, minor, patch);
}

} // namespace

// ---- the version floor and what is compared ---------------------------------

static void the_version_floor_is_lexicographic_over_the_byte_triple()
{
    const FcVersion bfOk = {25, 12, 5};
    const FcVersion bfLow = {25, 12, 4};
    const FcVersion bfNewer = {26, 0, 0};
    const FcVersion bfOld = {24, 99, 99};

    TEST_ASSERT_TRUE(kStandaloneFcFloors.supports(FcVariant::Betaflight, bfOk));
    TEST_ASSERT_FALSE(kStandaloneFcFloors.supports(FcVariant::Betaflight, bfLow));
    TEST_ASSERT_TRUE_MESSAGE(
        kStandaloneFcFloors.supports(FcVariant::Betaflight, bfNewer),
        "the Betaflight line is open-ended; calendar versioning has no major family");
    TEST_ASSERT_FALSE(kStandaloneFcFloors.supports(FcVariant::Betaflight, bfOld));
}

static void a_products_own_floors_decide()
{
    // A product that needs INAV 9 refuses an 8.x build the standalone accepts.
    const FcVersionFloors inavNine = {true, {25, 12, 5}, true, {9, 0, 0}};
    const FcVersion eight = {8, 0, 1};
    const FcVersion nine = {9, 0, 0};

    TEST_ASSERT_TRUE(kStandaloneFcFloors.supports(FcVariant::Inav, eight));
    TEST_ASSERT_FALSE(inavNine.supports(FcVariant::Inav, eight));
    TEST_ASSERT_TRUE(inavNine.supports(FcVariant::Inav, nine));

    FcVersion floor;
    TEST_ASSERT_TRUE(inavNine.floor(FcVariant::Inav, floor));
    TEST_ASSERT_EQUAL_UINT8(9, floor.major);
}

static void a_family_without_a_floor_is_unsupported()
{
    const FcVersionFloors betaflightOnly = {true, {25, 12, 5}, false, {0, 0, 0}};
    const FcVersion nine = {9, 0, 0};
    FcVersion floor;

    TEST_ASSERT_FALSE(betaflightOnly.supports(FcVariant::Inav, nine));
    TEST_ASSERT_FALSE(betaflightOnly.floor(FcVariant::Inav, floor));
    TEST_ASSERT_FALSE(kStandaloneFcFloors.supports(FcVariant::Other, nine));
}

static void inav_has_a_floor_and_no_ceiling()
{
    const FcVersion floor = {8, 0, 0};
    const FcVersion cited = {8, 0, 1}; // the citation tag sits above the floor
    const FcVersion nine = {9, 0, 0};
    const FcVersion seven = {7, 9, 9};

    TEST_ASSERT_TRUE(kStandaloneFcFloors.supports(FcVariant::Inav, floor));
    TEST_ASSERT_TRUE(kStandaloneFcFloors.supports(FcVariant::Inav, cited));
    TEST_ASSERT_TRUE_MESSAGE(kStandaloneFcFloors.supports(FcVariant::Inav, nine),
                             "INAV 9 was refused; the supported INAV range has no ceiling");
    TEST_ASSERT_FALSE_MESSAGE(kStandaloneFcFloors.supports(FcVariant::Inav, seven),
                              "a 7.x build passed the floor; 7.1.2 answers the capability probe and is unsupported");
}

// ---- the variant: checked first, and an unsupported one suppresses control --

static void an_unrecognised_variant_suppresses_camera_control()
{
    Identification id(kStandaloneFcFloors);
    identify(id, 0, "EMUF", 25, 12, 5);

    TEST_ASSERT_EQUAL((int)FcState::UnsupportedVariant, (int)id.state());
    TEST_ASSERT_FALSE_MESSAGE(id.identificationPermitsControl(),
                              "camera control was permitted for an unaudited FC variant");
}

static void the_variant_decides_before_the_floor_does()
{
    // The fixed ordering: a triple from an unaudited variant means nothing.
    Identification id(kStandaloneFcFloors);
    identify(id, 0, "EMUF", 1, 0, 0);

    TEST_ASSERT_EQUAL_MESSAGE((int)FcState::UnsupportedVariant, (int)id.state(),
                              "an unaudited variant was reported as a version problem");
}

static void a_variant_differing_only_in_a_later_byte_is_not_accepted()
{
    // The fork space is crowded, so an early-stopping compare would drive a
    // camera from an FC whose failsafe semantics were never audited.
    const char *nearMisses[4] = {"BTFX", "BTLF", "INAX", "INVA"};

    for (int i = 0; i < 4; i++)
    {
        Identification id(kStandaloneFcFloors);
        identify(id, 0, nearMisses[i], 25, 12, 5);

        TEST_ASSERT_EQUAL_MESSAGE((int)FcState::UnsupportedVariant, (int)id.state(),
                                  "a variant that is not BTFL or INAV was accepted");
        TEST_ASSERT_FALSE(id.identificationPermitsControl());
    }
}

static void an_old_supported_variant_is_a_version_problem()
{
    Identification id(kStandaloneFcFloors);
    identify(id, 0, "INAV", 7, 1, 0);

    TEST_ASSERT_EQUAL((int)FcState::UnsupportedVersion, (int)id.state());
    TEST_ASSERT_FALSE(id.identificationPermitsControl());
}

// ---- what one attempt may hold ----------------------------------------------

static void an_attempt_does_not_stitch_replies_across_sequences()
{
    // The one case where a version and a variant differ in origin.
    Identification id(kStandaloneFcFloors);
    id.beginAttempt(0);
    id.onApiVersion(1, 46);

    id.beginAttempt(1000);
    id.onVariant("BTFL");
    id.onVersion(25, 12, 5);

    TEST_ASSERT_FALSE_MESSAGE(id.complete(),
                              "an API version from an earlier sequence completed a later one");
    id.tick(2000);
    TEST_ASSERT_EQUAL((int)FcState::NotIdentified, (int)id.state());
}

static void a_redetected_fc_reports_nothing_from_the_previous_build()
{
    // The API version is part of "nothing": the capability probe reads it, so
    // carrying it across a reboot would probe the build that went away.
    Identification id(kStandaloneFcFloors);
    identify(id, 0, "BTFL", 25, 12, 5);
    TEST_ASSERT_EQUAL((int)FcState::Supported, (int)id.state());

    id.redetected();
    TEST_ASSERT_EQUAL_MESSAGE(0, id.apiMajor(),
                              "the API version survived a re-detection");
    TEST_ASSERT_EQUAL_MESSAGE(0, id.apiMinor(),
                              "the API version survived a re-detection");
    TEST_ASSERT_EQUAL((int)FcState::Identifying, (int)id.state());
    TEST_ASSERT_FALSE(id.complete());
}

// ---- the sequencer, driven directly -----------------------------------------

static void the_sequence_is_asked_for_in_order()
{
    Identification id(kStandaloneFcFloors);
    TEST_ASSERT_EQUAL((int)Identification::Answer::ApiVersion, (int)id.beginRequest(0));

    id.onApiVersion(1, 46);
    TEST_ASSERT_EQUAL((int)Identification::Answer::Variant, (int)id.beginRequest(50));

    id.onVariant("BTFL");
    TEST_ASSERT_EQUAL((int)Identification::Answer::Version, (int)id.beginRequest(100));
}

static void a_failed_transaction_restarts_the_sequence()
{
    // Resuming would let an API version from before an FC reboot complete an
    // identification of the build that replaced it.
    Identification id(kStandaloneFcFloors);
    id.beginRequest(0);
    id.onApiVersion(1, 46);
    TEST_ASSERT_EQUAL((int)Identification::Answer::Variant, (int)id.beginRequest(50));

    id.requestFailed();
    TEST_ASSERT_EQUAL_MESSAGE((int)Identification::Answer::ApiVersion,
                              (int)id.beginRequest(100),
                              "a failed transaction resumed the sequence instead of restarting it");
}

static void a_failure_does_not_push_out_the_completion_deadline()
{
    // The 2.0 s identification deadline is a deadline on completing. A failure
    // restarts the sequence and nothing else, or a busily failing FC would
    // never reach the state.
    Identification id(kStandaloneFcFloors);
    id.beginRequest(0);
    for (uint32_t t = 0; t < 2000; t += 100)
    {
        id.requestFailed();
        id.beginRequest(t);
        id.tick(t);
    }

    id.tick(2000);
    TEST_ASSERT_EQUAL_MESSAGE((int)FcState::NotIdentified, (int)id.state(),
                              "repeated failures moved the identification deadline");
}

static void a_complete_identification_is_re_confirmed_not_cached()
{
    Identification id(kStandaloneFcFloors);
    identify(id, 0, "BTFL", 25, 12, 5);
    TEST_ASSERT_TRUE(id.complete());

    TEST_ASSERT_EQUAL_MESSAGE((int)Identification::Answer::ApiVersion,
                              (int)id.beginRequest(100),
                              "a completed identification was not asked again");
    TEST_ASSERT_FALSE(id.complete());
    TEST_ASSERT_EQUAL_MESSAGE((int)FcState::Supported, (int)id.state(),
                              "re-confirming an identified FC dropped the outcome it had reached");
}

// ---- the MSP post-terminal retry --------------------------------------------

static void no_retry_begins_while_a_transaction_is_outstanding()
{
    PostTerminalRetry r;
    TEST_ASSERT_TRUE(r.mayStart(0));

    TEST_ASSERT_TRUE(r.tryStart(0));
    for (uint32_t t = 0; t < 10000; t += 100)
    {
        TEST_ASSERT_FALSE_MESSAGE(r.tryStart(t),
                                  "a retry was allowed while a transaction was still outstanding");
    }

    r.terminated(10000, false);
    TEST_ASSERT_FALSE(r.mayStart(10999));
    TEST_ASSERT_TRUE_MESSAGE(r.mayStart(11000),
                             "the backoff was not exactly 1.0 s after termination");
}

static void success_clears_the_backoff()
{
    // The request after a success is ordinary polling, not a retry.
    PostTerminalRetry r;
    TEST_ASSERT_TRUE(r.tryStart(0));
    r.terminated(500, true);
    TEST_ASSERT_TRUE_MESSAGE(r.mayStart(500),
                             "a successful transaction imposed a retry backoff");
}

static void a_second_transaction_cannot_be_opened_by_forgetting_to_ask()
{
    // Enforced by the only call that can break it.
    PostTerminalRetry r;
    TEST_ASSERT_TRUE(r.tryStart(0));
    TEST_ASSERT_FALSE_MESSAGE(r.tryStart(0),
                              "a second transaction was opened while the first was outstanding");
    TEST_ASSERT_TRUE(r.outstanding());
}

static void the_backoff_reports_how_long_it_has_left()
{
    // The control poller sleeps on this rather than re-deriving it.
    PostTerminalRetry r;
    TEST_ASSERT_EQUAL_MESSAGE(0, r.msUntilMayStart(0),
                              "an idle retry asked the caller to wait");

    TEST_ASSERT_TRUE(r.tryStart(0));
    r.terminated(1000, false);
    TEST_ASSERT_EQUAL(1000, r.msUntilMayStart(1000));
    TEST_ASSERT_EQUAL(1, r.msUntilMayStart(1999));
    TEST_ASSERT_EQUAL(0, r.msUntilMayStart(2000));

    // Success is not a retry, so there is nothing to wait for.
    PostTerminalRetry s;
    TEST_ASSERT_TRUE(s.tryStart(0));
    s.terminated(500, true);
    TEST_ASSERT_EQUAL(0, s.msUntilMayStart(500));
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(the_version_floor_is_lexicographic_over_the_byte_triple);
    RUN_TEST(inav_has_a_floor_and_no_ceiling);
    RUN_TEST(a_products_own_floors_decide);
    RUN_TEST(a_family_without_a_floor_is_unsupported);
    RUN_TEST(an_unrecognised_variant_suppresses_camera_control);
    RUN_TEST(the_variant_decides_before_the_floor_does);
    RUN_TEST(a_variant_differing_only_in_a_later_byte_is_not_accepted);
    RUN_TEST(an_old_supported_variant_is_a_version_problem);
    RUN_TEST(an_attempt_does_not_stitch_replies_across_sequences);
    RUN_TEST(a_redetected_fc_reports_nothing_from_the_previous_build);
    RUN_TEST(the_sequence_is_asked_for_in_order);
    RUN_TEST(a_failed_transaction_restarts_the_sequence);
    RUN_TEST(a_failure_does_not_push_out_the_completion_deadline);
    RUN_TEST(a_complete_identification_is_re_confirmed_not_cached);
    RUN_TEST(no_retry_begins_while_a_transaction_is_outstanding);
    RUN_TEST(success_clears_the_backoff);
    RUN_TEST(a_second_transaction_cannot_be_opened_by_forgetting_to_ask);
    RUN_TEST(the_backoff_reports_how_long_it_has_left);
    return UNITY_END();
}
