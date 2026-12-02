// DiagDerive's derivation, row by row: each condition raised from the input
// that owns it and from nothing else, the state and detail the row names, the
// ever-identified bit that tells "stopped answering" from "never detected"
// kept and never cleared, and the per-pass rebuild -- an input that clears
// ends its condition on the next pass.

#include <unity.h>

#include "DiagDerive.h"

void setUp() {}
void tearDown() {}

namespace
{

// A healthy bridge: supported FC, RC current, OSD capable and on, both
// documents Ok, nothing lost. Every test starts here and changes one thing.
DiagInputs healthy()
{
    DiagInputs in;
    in.fc = FcState::Supported;
    in.osdCapable = true;
    in.osdSend = true;
    in.rcCurrent = true;
    return in;
}

const Diagnostics::Active *only(const Diagnostics &d, Condition c)
{
    TEST_ASSERT_EQUAL_UINT8(1, d.count());
    const Diagnostics::Active *a = d.find(c);
    TEST_ASSERT_NOT_NULL(a);
    return a;
}

} // namespace

static void a_healthy_bridge_raises_nothing()
{
    DiagDerive dd;
    Diagnostics d;
    dd.derive(healthy(), d);
    TEST_ASSERT_EQUAL_UINT8(0, d.count());
    TEST_ASSERT_FALSE(d.attentionRequired());
    TEST_ASSERT_TRUE(dd.fcEverSupported());
}

// FC never detected: identifying is not yet a condition; NotIdentified, the
// identification deadline's terminal, with no FC ever identified as supported
// is "never detected".
static void never_detected_is_the_terminal_with_no_fc_ever_identified()
{
    DiagDerive dd;
    Diagnostics d;
    DiagInputs in = healthy();

    in.fc = FcState::Identifying;
    dd.derive(in, d);
    TEST_ASSERT_EQUAL_UINT8(0, d.count());
    TEST_ASSERT_FALSE(dd.fcEverSupported());

    in.fc = FcState::NotIdentified;
    dd.derive(in, d);
    const Diagnostics::Active *a = only(d, Condition::FcNeverDetected);
    TEST_ASSERT_EQUAL(CapabilityState::Failed, a->s);
    TEST_ASSERT_TRUE(d.attentionRequired());
}

// After a supported FC answered, quiet is "stopped answering", whether
// the link is re-identifying or has given up, and RC data is gone with it.
static void stopped_answering_needs_an_fc_that_once_answered()
{
    DiagDerive dd;
    Diagnostics d;
    DiagInputs in = healthy();
    dd.derive(in, d);

    in.fc = FcState::Identifying;
    dd.derive(in, d);
    TEST_ASSERT_EQUAL_UINT8(2, d.count());
    TEST_ASSERT_TRUE(d.active(Condition::FcStoppedAnswering));
    TEST_ASSERT_FALSE(d.active(Condition::FcNeverDetected));
    const Diagnostics::Active *rc = d.find(Condition::NoRcData);
    TEST_ASSERT_NOT_NULL(rc);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)NoRcDataWhy::FcUnavailable, rc->detail);

    in.fc = FcState::NotIdentified;
    dd.derive(in, d);
    TEST_ASSERT_TRUE(d.active(Condition::FcStoppedAnswering));
    TEST_ASSERT_FALSE(d.active(Condition::FcNeverDetected));

    // The bit never clears within a session.
    TEST_ASSERT_TRUE(dd.fcEverSupported());
}

// An FC identified as unsupported never gave the bridge a working path, so its
// silence is "never detected", not "stopped answering".
static void an_unsupported_fc_that_falls_silent_was_never_detected()
{
    DiagDerive dd;
    Diagnostics d;
    DiagInputs in = healthy();

    in.fc = FcState::UnsupportedVersion;
    dd.derive(in, d);
    TEST_ASSERT_TRUE(d.active(Condition::FcUnsupportedVersion));
    TEST_ASSERT_FALSE(dd.fcEverSupported());

    in.fc = FcState::Identifying;
    dd.derive(in, d);
    TEST_ASSERT_FALSE(d.active(Condition::FcStoppedAnswering));

    in.fc = FcState::NotIdentified;
    dd.derive(in, d);
    TEST_ASSERT_TRUE(d.active(Condition::FcNeverDetected));
    TEST_ASSERT_FALSE(d.active(Condition::FcStoppedAnswering));
}

// The two unsupported answers, each its own condition, both Unsupported.
static void unsupported_variant_and_version_are_distinct()
{
    DiagDerive dd;
    Diagnostics d;
    DiagInputs in = healthy();

    in.fc = FcState::UnsupportedVariant;
    dd.derive(in, d);
    TEST_ASSERT_EQUAL(CapabilityState::Unsupported, only(d, Condition::FcUnsupportedVariant)->s);

    in.fc = FcState::UnsupportedVersion;
    dd.derive(in, d);
    TEST_ASSERT_EQUAL(CapabilityState::Unsupported, only(d, Condition::FcUnsupportedVersion)->s);
    TEST_ASSERT_TRUE(d.attentionRequired());
}

// The OSD: the preference off is Disabled and asks for nothing; a supported FC
// without the mechanism is Unsupported with the Capability detail.
static void osd_unavailable_disabled_versus_unsupported()
{
    DiagDerive dd;
    Diagnostics d;
    DiagInputs in = healthy();

    in.osdSend = false;
    dd.derive(in, d);
    TEST_ASSERT_EQUAL(CapabilityState::Disabled, only(d, Condition::OsdUnavailable)->s);
    TEST_ASSERT_FALSE(d.attentionRequired());

    in.osdSend = true;
    in.osdCapable = false;
    dd.derive(in, d);
    const Diagnostics::Active *a = only(d, Condition::OsdUnavailable);
    TEST_ASSERT_EQUAL(CapabilityState::Unsupported, a->s);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)OsdUnavailableWhy::Capability, a->detail);
    TEST_ASSERT_TRUE(d.attentionRequired());

    // An FC that has not identified says nothing about its OSD.
    in.fc = FcState::Identifying;
    dd.derive(in, d);
    TEST_ASSERT_FALSE(d.active(Condition::OsdUnavailable));
}

// A supported FC reporting no current RC data.
static void no_rc_data_from_a_supported_fc()
{
    DiagDerive dd;
    Diagnostics d;
    DiagInputs in = healthy();
    in.rcCurrent = false;
    dd.derive(in, d);
    const Diagnostics::Active *a = only(d, Condition::NoRcData);
    TEST_ASSERT_EQUAL(CapabilityState::Failed, a->s);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)NoRcDataWhy::FcReportsNone, a->detail);
}

// Configuration integrity: Reset per document, and Degraded as one condition
// naming which.
static void the_store_rows()
{
    DiagDerive dd;
    Diagnostics d;
    DiagInputs in = healthy();

    in.configLoad = LoadResult::Reset;
    dd.derive(in, d);
    TEST_ASSERT_EQUAL(CapabilityState::Failed, only(d, Condition::ConfigReset)->s);

    in.configLoad = LoadResult::Ok;
    in.pairLoad = LoadResult::Reset;
    dd.derive(in, d);
    TEST_ASSERT_EQUAL(CapabilityState::Failed, only(d, Condition::PairingLost)->s);

    in.pairLoad = LoadResult::Degraded;
    in.configLoad = LoadResult::Degraded;
    dd.derive(in, d);
    const Diagnostics::Active *a = only(d, Condition::StorageDegraded);
    TEST_ASSERT_EQUAL_UINT8(kStorageDocConfig | kStorageDocPair, a->detail);

    in.pairLoad = LoadResult::Ok;
    dd.derive(in, d);
    TEST_ASSERT_EQUAL_UINT8(kStorageDocConfig, only(d, Condition::StorageDegraded)->detail);

    // A store never written lost nothing: a new bridge raises no store row.
    in.configLoad = LoadResult::Blank;
    in.pairLoad = LoadResult::Blank;
    dd.derive(in, d);
    TEST_ASSERT_EQUAL_UINT8(0, d.count());
}

// Pairing integrity: one entry per slot, the slot in the detail.
static void pairing_integrity_is_per_slot()
{
    DiagDerive dd;
    Diagnostics d;
    DiagInputs in = healthy();
    in.pairingIntegrityLost = (1u << 0) | (1u << 2); // slots 1 and 3
    dd.derive(in, d);
    TEST_ASSERT_EQUAL_UINT8(2, d.count());
    bool slot1 = false, slot3 = false;
    for (uint8_t i = 0; i < d.count(); i++)
    {
        TEST_ASSERT_EQUAL(Condition::PairingIntegrity, d.at(i).c);
        if (d.at(i).detail == 1)
            slot1 = true;
        if (d.at(i).detail == 3)
            slot3 = true;
    }
    TEST_ASSERT_TRUE(slot1 && slot3);
    TEST_ASSERT_TRUE(d.attentionRequired());
}

// The Setup service and internal-fault rows, and the LED's first input.
static void the_service_and_internal_rows()
{
    DiagDerive dd;
    Diagnostics d;
    DiagInputs in = healthy();

    in.setupServiceFailed = true;
    dd.derive(in, d);
    TEST_ASSERT_EQUAL(CapabilityState::Failed, only(d, Condition::SetupServiceFailed)->s);
    TEST_ASSERT_FALSE(d.internalFault());

    in.setupServiceFailed = false;
    in.internalFault = true;
    dd.derive(in, d);
    TEST_ASSERT_TRUE(d.internalFault());
    TEST_ASSERT_TRUE(d.attentionRequired());
}

// The set is rebuilt each pass, so an input that clears ends its condition
// with nothing to remember to end it.
// ---- the camera rows --------------------------------------------------------

// A bridge with its camera stack, one camera paired and heard.
DiagInputs withCamera()
{
    DiagInputs in = healthy();
    in.cameraStack = true;
    in.pairedCameras = 1;
    in.anyCameraDetected = true;
    return in;
}

// Inactive paired cameras: an empty set is Unconfigured and never attention; a
// set none of which is available is Failed -- once the listening is over.
static void no_camera_detectable_is_unconfigured_for_an_empty_set()
{
    DiagDerive dd;
    Diagnostics d;
    DiagInputs in = withCamera();
    dd.derive(in, d);
    TEST_ASSERT_EQUAL_UINT8(0, d.count());

    in.pairedCameras = 0;
    dd.derive(in, d);
    TEST_ASSERT_EQUAL(CapabilityState::Unconfigured, only(d, Condition::NoCameraDetectable)->s);
    TEST_ASSERT_FALSE(d.attentionRequired());

    in = withCamera();
    in.anyCameraDetected = false;
    in.cameraListening = true;
    dd.derive(in, d);
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(0, d.count(), "a camera was judged absent while still being listened for");
    in.cameraListening = false;
    dd.derive(in, d);
    TEST_ASSERT_EQUAL(CapabilityState::Failed, only(d, Condition::NoCameraDetectable)->s);
    // Failed, and still no attention: the state says the bridge looked and
    // found nothing, the veto says that is the camera's affair.
    TEST_ASSERT_FALSE(d.attentionRequired());

    // A bind suspends availability: the last current reading stands, both ways.
    in.availabilityCurrent = false;
    in.anyCameraDetected = true;
    dd.derive(in, d);
    TEST_ASSERT_TRUE(d.active(Condition::NoCameraDetectable));
    in.availabilityCurrent = true;
    dd.derive(in, d);
    TEST_ASSERT_EQUAL_UINT8(0, d.count());
    in.availabilityCurrent = false;
    in.anyCameraDetected = false;
    dd.derive(in, d);
    TEST_ASSERT_EQUAL_UINT8(0, d.count());
}

// The active camera offline, with its sub-state; suppressed while the bridge
// holds the connection closed by its own act, a pairing bind or a firmware
// update.
static void the_active_camera_offline_carries_its_state_and_not_while_the_bridge_holds()
{
    DiagDerive dd;
    Diagnostics d;
    DiagInputs in = withCamera();
    in.activeOffline = true;
    in.activeTruthState = 7;
    dd.derive(in, d);
    const Diagnostics::Active *a = only(d, Condition::ActiveCameraOffline);
    TEST_ASSERT_EQUAL(CapabilityState::Failed, a->s);
    TEST_ASSERT_EQUAL_UINT8(7, a->detail);

    in.bridgeHolds = true;
    dd.derive(in, d);
    TEST_ASSERT_EQUAL_UINT8(0, d.count());
}

// An unsupported camera model, per slot, and never attention.
static void an_unsupported_model_is_per_slot_and_never_attention()
{
    DiagDerive dd;
    Diagnostics d;
    DiagInputs in = withCamera();
    in.modelUnsupported = (uint8_t)((1u << 1) | (1u << 4));
    dd.derive(in, d);
    TEST_ASSERT_EQUAL_UINT8(2, d.count());
    for (uint8_t i = 0; i < d.count(); i++)
    {
        TEST_ASSERT_EQUAL(Condition::CameraModelUnsupported, d.at(i).c);
        TEST_ASSERT_EQUAL(CapabilityState::Unsupported, d.at(i).s);
        TEST_ASSERT_TRUE(d.at(i).detail == 2 || d.at(i).detail == 5);
    }
    TEST_ASSERT_FALSE(d.attentionRequired());
}

// The camera function turned off is Disabled, never attention, and it REPLACES
// the absence row in RUN and in SETUP alike -- a radio that listened to
// nothing has found no camera missing. Nothing else is raised by it alone. An
// empty set still says so, because that is a different fact with its own fix.
static void a_turned_off_camera_function_is_disabled_and_nothing_else()
{
    DiagDerive dd;
    Diagnostics d;
    DiagInputs in = withCamera();
    in.cameraFunctionOff = true;
    in.anyCameraDetected = false; // what a boot that never scanned reads
    in.cameraListening = false;
    dd.derive(in, d);
    const Diagnostics::Active *a = only(d, Condition::CameraFunctionOff);
    TEST_ASSERT_EQUAL(CapabilityState::Disabled, a->s);
    TEST_ASSERT_FALSE(d.attentionRequired());

    in.pairedCameras = 0;
    dd.derive(in, d);
    TEST_ASSERT_EQUAL_UINT8(2, d.count());
    TEST_ASSERT_TRUE(d.active(Condition::CameraFunctionOff));
    TEST_ASSERT_EQUAL(CapabilityState::Unconfigured, d.find(Condition::NoCameraDetectable)->s);
    TEST_ASSERT_FALSE(d.attentionRequired());

    // Turned back on, the same inputs are an absence again.
    in = withCamera();
    in.anyCameraDetected = false;
    dd.derive(in, d);
    TEST_ASSERT_EQUAL(CapabilityState::Failed, only(d, Condition::NoCameraDetectable)->s);
}

// With no camera stack, the camera rows derive clear whatever else is said.
static void without_a_camera_stack_the_camera_rows_are_clear()
{
    DiagDerive dd;
    Diagnostics d;
    DiagInputs in = healthy();
    in.activeOffline = true;
    in.modelUnsupported = 0xFF;
    dd.derive(in, d);
    TEST_ASSERT_EQUAL_UINT8(0, d.count());
}

static void a_cleared_input_ends_its_condition()
{
    DiagDerive dd;
    Diagnostics d;
    DiagInputs in = healthy();
    in.rcCurrent = false;
    in.configLoad = LoadResult::Reset;
    dd.derive(in, d);
    TEST_ASSERT_EQUAL_UINT8(2, d.count());

    dd.derive(healthy(), d);
    TEST_ASSERT_EQUAL_UINT8(0, d.count());
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(a_healthy_bridge_raises_nothing);
    RUN_TEST(never_detected_is_the_terminal_with_no_fc_ever_identified);
    RUN_TEST(stopped_answering_needs_an_fc_that_once_answered);
    RUN_TEST(an_unsupported_fc_that_falls_silent_was_never_detected);
    RUN_TEST(unsupported_variant_and_version_are_distinct);
    RUN_TEST(osd_unavailable_disabled_versus_unsupported);
    RUN_TEST(no_rc_data_from_a_supported_fc);
    RUN_TEST(the_store_rows);
    RUN_TEST(pairing_integrity_is_per_slot);
    RUN_TEST(the_service_and_internal_rows);
    RUN_TEST(no_camera_detectable_is_unconfigured_for_an_empty_set);
    RUN_TEST(the_active_camera_offline_carries_its_state_and_not_while_the_bridge_holds);
    RUN_TEST(an_unsupported_model_is_per_slot_and_never_attention);
    RUN_TEST(a_turned_off_camera_function_is_disabled_and_nothing_else);
    RUN_TEST(without_a_camera_stack_the_camera_rows_are_clear);
    RUN_TEST(a_cleared_input_ends_its_condition);
    return UNITY_END();
}
