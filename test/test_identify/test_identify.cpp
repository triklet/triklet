#include <unity.h>

#include "Identification.h"
#include "MspRetry.h"

void setUp() {}
void tearDown() {}

namespace
{
void identify(Identification &id, uint32_t now, const char *fourcc,
              uint8_t major, uint8_t minor, uint8_t patch)
{
    id.beginRequest(now);
    id.onApiVersion(1, 47);
    id.onVariant(fourcc);
    id.onVersion(major, minor, patch);
}

} // namespace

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
    const FcVersion cited = {8, 0, 1};
    const FcVersion nine = {9, 0, 0};
    const FcVersion seven = {7, 9, 9};

    TEST_ASSERT_TRUE(kStandaloneFcFloors.supports(FcVariant::Inav, floor));
    TEST_ASSERT_TRUE(kStandaloneFcFloors.supports(FcVariant::Inav, cited));
    TEST_ASSERT_TRUE_MESSAGE(kStandaloneFcFloors.supports(FcVariant::Inav, nine),
                             "INAV 9 was refused; the supported INAV range has no ceiling");
    TEST_ASSERT_FALSE_MESSAGE(kStandaloneFcFloors.supports(FcVariant::Inav, seven),
                              "a 7.x build passed the floor; 7.1.2 answers the capability probe and is unsupported");
}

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
    Identification id(kStandaloneFcFloors);
    identify(id, 0, "EMUF", 1, 0, 0);

    TEST_ASSERT_EQUAL_MESSAGE((int)FcState::UnsupportedVariant, (int)id.state(),
                              "an unaudited variant was reported as a version problem");
}

static void a_variant_differing_only_in_a_later_byte_is_not_accepted()
{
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

static void an_attempt_does_not_stitch_replies_across_sequences()
{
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
    PostTerminalRetry r;
    TEST_ASSERT_TRUE(r.tryStart(0));
    r.terminated(500, true);
    TEST_ASSERT_TRUE_MESSAGE(r.mayStart(500),
                             "a successful transaction imposed a retry backoff");
}

static void a_second_transaction_cannot_be_opened_by_forgetting_to_ask()
{
    PostTerminalRetry r;
    TEST_ASSERT_TRUE(r.tryStart(0));
    TEST_ASSERT_FALSE_MESSAGE(r.tryStart(0),
                              "a second transaction was opened while the first was outstanding");
    TEST_ASSERT_TRUE(r.outstanding());
}

static void the_backoff_reports_how_long_it_has_left()
{
    PostTerminalRetry r;
    TEST_ASSERT_EQUAL_MESSAGE(0, r.msUntilMayStart(0),
                              "an idle retry asked the caller to wait");

    TEST_ASSERT_TRUE(r.tryStart(0));
    r.terminated(1000, false);
    TEST_ASSERT_EQUAL(1000, r.msUntilMayStart(1000));
    TEST_ASSERT_EQUAL(1, r.msUntilMayStart(1999));
    TEST_ASSERT_EQUAL(0, r.msUntilMayStart(2000));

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
