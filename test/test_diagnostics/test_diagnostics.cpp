// The Diagnostics model: the six capability states, the four classes and their
// presentation order, the Setup header's attention summary, and the
// internal-fault answer the indicator reads.

#include <unity.h>

#include "Diagnostics.h"

void setUp() {}
void tearDown() {}

namespace
{

const Condition kAllConditions[] = {
    Condition::FcNeverDetected,
    Condition::FcStoppedAnswering,
    Condition::FcUnsupportedVariant,
    Condition::FcUnsupportedVersion,
    Condition::OsdUnavailable,
    Condition::NoRcData,
    Condition::NoCameraDetectable,
    Condition::ActiveCameraOffline,
    Condition::CameraModelUnsupported,
    Condition::PairingIntegrity,
    Condition::CameraFunctionOff,
    Condition::ConfigReset,
    Condition::PairingLost,
    Condition::StorageDegraded,
    Condition::SetupServiceFailed,
    Condition::InternalFault,
};

// The loops below walk this array bounded by kConditionCount, so a condition
// added to the enum and not to the array would read past the end rather than
// fail. Held here instead.
static_assert(sizeof(kAllConditions) / sizeof(kAllConditions[0]) == kConditionCount,
              "kAllConditions no longer lists every Condition");

} // namespace

static void a_fresh_set_is_empty_and_asks_for_nothing()
{
    Diagnostics d;
    TEST_ASSERT_EQUAL_UINT8(0, d.count());
    TEST_ASSERT_FALSE(d.internalFault());
    TEST_ASSERT_FALSE(d.attentionRequired());
    TEST_ASSERT_NULL(d.find(Condition::FcNeverDetected));
}

// The pass rebuilds the set, so a condition ends by not being raised.
static void clearing_ends_every_condition()
{
    Diagnostics d;
    d.raise(Condition::FcNeverDetected, CapabilityState::Failed);
    d.raise(Condition::ConfigReset, CapabilityState::Failed);
    TEST_ASSERT_EQUAL_UINT8(2, d.count());

    d.clear();
    TEST_ASSERT_EQUAL_UINT8(0, d.count());
    TEST_ASSERT_FALSE(d.active(Condition::FcNeverDetected));
    TEST_ASSERT_FALSE(d.attentionRequired());
}

// Two answers about one capability in one pass would be a contradiction
// between presentations, which must never disagree.
static void raising_the_same_condition_twice_replaces_it()
{
    Diagnostics d;
    d.raise(Condition::OsdUnavailable, CapabilityState::Unsupported,
            (uint8_t)OsdUnavailableWhy::Capability);
    d.raise(Condition::OsdUnavailable, CapabilityState::Failed,
            (uint8_t)OsdUnavailableWhy::Transport);

    TEST_ASSERT_EQUAL_UINT8(1, d.count());
    const Diagnostics::Active *a = d.find(Condition::OsdUnavailable);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_EQUAL(CapabilityState::Failed, a->s);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)OsdUnavailableWhy::Transport, a->detail);
}

// An unsupported camera model and lost pairing material are conditions on ONE
// camera: the slot is half the identity, so two cameras carrying the same
// condition are two entries.
static void a_per_slot_condition_is_held_once_per_slot()
{
    Diagnostics d;
    d.raise(Condition::PairingIntegrity, CapabilityState::Failed, 1);
    d.raise(Condition::PairingIntegrity, CapabilityState::Failed, 3);
    TEST_ASSERT_EQUAL_UINT8(2, d.count());

    // The same slot again is still a replacement.
    d.raise(Condition::PairingIntegrity, CapabilityState::Failed, 3);
    TEST_ASSERT_EQUAL_UINT8(2, d.count());

    // find() answers with the first; a presentation that cares walks the set.
    const Diagnostics::Active *a = d.find(Condition::PairingIntegrity);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_EQUAL_UINT8(1, a->detail);
}

// Every condition is retained internally, however many there are. The set is
// sized for every distinct identity, so nothing is dropped.
//
// This is also where kMaxActive is held to the conditionIsPerSlot table: the
// total is computed from the table rather than restated, so making a third
// condition per-slot without widening the set fails here.
static void every_distinct_identity_fits_at_once()
{
    Diagnostics d;
    uint8_t expected = 0;
    uint8_t perSlot = 0;

    for (uint8_t i = 0; i < kConditionCount; i++)
    {
        const Condition c = kAllConditions[i];
        if (conditionIsPerSlot(c))
        {
            perSlot++;
            for (uint8_t slot = 1; slot <= kCameraSlots; slot++)
            {
                d.raise(c, CapabilityState::Failed, slot);
                expected++;
            }
        }
        else
        {
            d.raise(c, CapabilityState::Failed);
            expected++;
        }
    }

    TEST_ASSERT_EQUAL_UINT8(Diagnostics::kPerSlotConditions, perSlot);
    TEST_ASSERT_EQUAL_UINT8(Diagnostics::kMaxActive, expected);
    TEST_ASSERT_EQUAL_UINT8(expected, d.count());

    for (uint8_t i = 0; i < kConditionCount; i++)
    {
        TEST_ASSERT_TRUE(d.active(kAllConditions[i]));
    }
}

// Each condition's diagnostic class: the class is a summary beside the
// condition, never a replacement for it.
static void each_condition_carries_its_diagnostic_class()
{
    TEST_ASSERT_EQUAL(DiagClass::Communication, Diagnostics::classOf(Condition::FcNeverDetected));
    TEST_ASSERT_EQUAL(DiagClass::Communication, Diagnostics::classOf(Condition::FcStoppedAnswering));

    TEST_ASSERT_EQUAL(DiagClass::ProtocolCompatibility,
                      Diagnostics::classOf(Condition::FcUnsupportedVariant));
    TEST_ASSERT_EQUAL(DiagClass::ProtocolCompatibility,
                      Diagnostics::classOf(Condition::FcUnsupportedVersion));

    // A missing OSD capability degrades the bridge's OSD service; the FC
    // itself stays valid, so this is not a compatibility condition.
    TEST_ASSERT_EQUAL(DiagClass::ServiceDegraded, Diagnostics::classOf(Condition::OsdUnavailable));
    TEST_ASSERT_EQUAL(DiagClass::ServiceDegraded, Diagnostics::classOf(Condition::NoRcData));
    TEST_ASSERT_EQUAL(DiagClass::ServiceDegraded,
                      Diagnostics::classOf(Condition::ActiveCameraOffline));

    TEST_ASSERT_EQUAL(DiagClass::SystemConfiguration, Diagnostics::classOf(Condition::ConfigReset));
    TEST_ASSERT_EQUAL(DiagClass::SystemConfiguration,
                      Diagnostics::classOf(Condition::StorageDegraded));
    TEST_ASSERT_EQUAL(DiagClass::SystemConfiguration, Diagnostics::classOf(Condition::InternalFault));
}

// The classes' priority order, which is presentation only.
static void the_classes_order_system_protocol_communication_then_degraded()
{
    const uint8_t system = Diagnostics::priorityOf(DiagClass::SystemConfiguration);
    const uint8_t proto = Diagnostics::priorityOf(DiagClass::ProtocolCompatibility);
    const uint8_t comms = Diagnostics::priorityOf(DiagClass::Communication);
    const uint8_t degr = Diagnostics::priorityOf(DiagClass::ServiceDegraded);

    TEST_ASSERT_TRUE(system < proto);
    TEST_ASSERT_TRUE(proto < comms);
    TEST_ASSERT_TRUE(comms < degr);
}

// Three of the six answers are the configuration speaking, and none of them
// asks for attention.
static void configuration_states_are_never_attention()
{
    const CapabilityState quiet[] = {
        CapabilityState::Operational,
        CapabilityState::Unconfigured,
        CapabilityState::Disabled,
    };

    for (uint8_t i = 0; i < sizeof(quiet) / sizeof(quiet[0]); i++)
    {
        Diagnostics d;
        for (uint8_t j = 0; j < kConditionCount; j++)
        {
            d.raise(kAllConditions[j], quiet[i]);
        }
        TEST_ASSERT_FALSE(d.attentionRequired());
    }
}

// The FC conditions stand on their state alone; no part of the
// configuration can excuse one.
static void the_fc_conditions_ask_for_attention()
{
    // The state belongs to the row, not to the row's position: a row inserted
    // here must not silently change what another row asserts.
    const struct
    {
        Condition c;
        CapabilityState s;
    } fc[] = {
        {Condition::FcNeverDetected, CapabilityState::Failed},
        {Condition::FcStoppedAnswering, CapabilityState::Failed},
        {Condition::FcUnsupportedVariant, CapabilityState::Unsupported},
        {Condition::FcUnsupportedVersion, CapabilityState::Unsupported},
    };

    for (uint8_t i = 0; i < sizeof(fc) / sizeof(fc[0]); i++)
    {
        Diagnostics d;
        d.raise(fc[i].c, fc[i].s);
        TEST_ASSERT_TRUE(d.attentionRequired());
    }
}

// An unsupported camera model: shown on that camera's card and its candidate
// row only, alone among the conditions in never reaching the dialog, and it
// never asks for attention. It is a standing property of a stored record, not
// a capability that has gone away.
static void an_unsupported_camera_model_never_lights_the_indicator()
{
    Diagnostics d;
    d.raise(Condition::CameraModelUnsupported, CapabilityState::Unsupported, 2);

    TEST_ASSERT_TRUE(d.active(Condition::CameraModelUnsupported));
    TEST_ASSERT_FALSE(d.attentionRequired());
}

// A camera's availability is not the bridge's health. Both stay in the set for
// the OSD and the Setup page, in the state the derivation raises them in, and
// neither asks for attention.
static void a_cameras_availability_never_lights_the_indicator()
{
    Diagnostics d;
    d.raise(Condition::NoCameraDetectable, CapabilityState::Failed);
    d.raise(Condition::ActiveCameraOffline, CapabilityState::Failed, 1); // a sub-state as detail
    TEST_ASSERT_TRUE(d.active(Condition::NoCameraDetectable));
    TEST_ASSERT_TRUE(d.active(Condition::ActiveCameraOffline));
    TEST_ASSERT_FALSE(d.attentionRequired());

    // Unknown is the state that asks for attention on its own everywhere
    // else; the veto is on the condition, not the state.
    Diagnostics f;
    f.raise(Condition::ActiveCameraOffline, CapabilityState::Unknown);
    TEST_ASSERT_FALSE(f.attentionRequired());
}

// A camera function the user turned off is configuration, not a fault. Vetoed
// on the condition as well as excused by its state, so no state it might later
// be raised in asks for attention.
static void a_turned_off_camera_function_never_lights_the_indicator()
{
    Diagnostics d;
    d.raise(Condition::CameraFunctionOff, CapabilityState::Disabled);
    TEST_ASSERT_TRUE(d.active(Condition::CameraFunctionOff));
    TEST_ASSERT_FALSE(d.attentionRequired());

    Diagnostics f;
    f.raise(Condition::CameraFunctionOff, CapabilityState::Unknown);
    TEST_ASSERT_FALSE(f.attentionRequired());
    TEST_ASSERT_EQUAL(GuidanceId::None, Diagnostics::guidanceFor(Condition::CameraFunctionOff));
}

// Lost pairing material: paired and unusable. A paired camera the bridge can
// never reach is a capability the configuration asks for and cannot have, so
// it asks for attention. A camera's availability is excused, not this: a
// record whose material is gone is not a camera that is away.
static void pairing_material_lost_is_attention()
{
    Diagnostics d;
    d.raise(Condition::PairingIntegrity, CapabilityState::Failed, 1);
    TEST_ASSERT_TRUE(d.attentionRequired());
}

// Missing information stays Unknown, and Unknown is not Operational -- it
// still asks for attention.
static void an_unknown_state_asks_for_attention()
{
    Diagnostics d;
    d.raise(Condition::NoRcData, CapabilityState::Unknown);
    TEST_ASSERT_TRUE(d.attentionRequired());
}

// The LED's first input, and its own. Not an exclusion from the
// summary -- see internal_fault_is_in_the_summary_and_named_separately below;
// what this pins is that internalFault() names THAT condition and no other.
static void internal_fault_is_that_one_condition_alone()
{
    Diagnostics d;
    d.raise(Condition::SetupServiceFailed, CapabilityState::Failed);
    TEST_ASSERT_FALSE(d.internalFault());

    d.raise(Condition::InternalFault, CapabilityState::Failed);
    TEST_ASSERT_TRUE(d.internalFault());

    d.clear();
    TEST_ASSERT_FALSE(d.internalFault());
}

// The other half: InternalFault is IN the summary. A fresh set holding it
// alone, because anything else raised here would make attentionRequired()
// true on its own and the assertion would pin nothing. internalFault() is a
// second reading of the same entry, not a third state: the summary counts it
// like any other condition, and the indicator reads internalFault() because
// it gives Internal Fault the higher presentation priority
// (lib/Led/Indicator.h).
static void internal_fault_is_in_the_summary_and_named_separately()
{
    Diagnostics d;
    d.raise(Condition::InternalFault, CapabilityState::Failed);

    TEST_ASSERT_EQUAL_UINT8(1, d.count());
    TEST_ASSERT_TRUE(d.attentionRequired());
    TEST_ASSERT_TRUE(d.internalFault());
}

// The condition-to-guidance mapping is many-to-one, and its absence is stated
// rather than implied by a missing row.
static void guidance_is_shared_where_the_chapter_shares_it()
{
    TEST_ASSERT_EQUAL(GuidanceId::ShowDetectedAndSupported,
                      Diagnostics::guidanceFor(Condition::FcUnsupportedVariant));
    TEST_ASSERT_EQUAL(GuidanceId::ShowDetectedAndSupported,
                      Diagnostics::guidanceFor(Condition::FcUnsupportedVersion));

    // The two FC conditions are distinct, and so is their guidance -- check
    // the initial configuration, or the path that worked.
    TEST_ASSERT_EQUAL(GuidanceId::EnableMspOnThisUart,
                      Diagnostics::guidanceFor(Condition::FcNeverDetected));
    TEST_ASSERT_EQUAL(GuidanceId::CheckFcPowerAndTheLink,
                      Diagnostics::guidanceFor(Condition::FcStoppedAnswering));

    TEST_ASSERT_EQUAL(GuidanceId::None, Diagnostics::guidanceFor(Condition::StorageDegraded));
    TEST_ASSERT_EQUAL(GuidanceId::None, Diagnostics::guidanceFor(Condition::ActiveCameraOffline));
}

// Configuration integrity: one condition naming which stored documents lost
// their redundancy, and both can have lost it at once.
static void storage_degraded_names_both_documents_in_one_condition()
{
    Diagnostics d;
    d.raise(Condition::StorageDegraded, CapabilityState::Failed,
            (uint8_t)(kStorageDocConfig | kStorageDocPair));

    TEST_ASSERT_EQUAL_UINT8(1, d.count());
    const Diagnostics::Active *a = d.find(Condition::StorageDegraded);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_TRUE((a->detail & kStorageDocConfig) != 0);
    TEST_ASSERT_TRUE((a->detail & kStorageDocPair) != 0);
}

// The publish step's notion of change: order is not a difference, a state or
// a detail is, and so is a condition present in one set only.
static void two_sets_are_equal_by_content_and_not_by_order()
{
    Diagnostics a;
    a.raise(Condition::ConfigReset, CapabilityState::Failed);
    a.raise(Condition::PairingIntegrity, CapabilityState::Failed, 2);

    Diagnostics b;
    b.raise(Condition::PairingIntegrity, CapabilityState::Failed, 2);
    b.raise(Condition::ConfigReset, CapabilityState::Failed);
    TEST_ASSERT_TRUE(a == b);

    b.raise(Condition::PairingIntegrity, CapabilityState::Failed, 3); // a third entry
    TEST_ASSERT_TRUE(a != b);

    Diagnostics c;
    c.raise(Condition::ConfigReset, CapabilityState::Unknown); // same condition, other state
    c.raise(Condition::PairingIntegrity, CapabilityState::Failed, 2);
    TEST_ASSERT_TRUE(a != c);

    Diagnostics d;
    d.raise(Condition::ConfigReset, CapabilityState::Failed);
    d.raise(Condition::PairingIntegrity, CapabilityState::Failed, 5); // same condition, other slot
    TEST_ASSERT_TRUE(a != d);

    TEST_ASSERT_TRUE(Diagnostics() == Diagnostics());
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(two_sets_are_equal_by_content_and_not_by_order);
    RUN_TEST(a_fresh_set_is_empty_and_asks_for_nothing);
    RUN_TEST(clearing_ends_every_condition);
    RUN_TEST(raising_the_same_condition_twice_replaces_it);
    RUN_TEST(a_per_slot_condition_is_held_once_per_slot);
    RUN_TEST(every_distinct_identity_fits_at_once);
    RUN_TEST(each_condition_carries_its_diagnostic_class);
    RUN_TEST(the_classes_order_system_protocol_communication_then_degraded);
    RUN_TEST(configuration_states_are_never_attention);
    RUN_TEST(the_fc_conditions_ask_for_attention);
    RUN_TEST(an_unsupported_camera_model_never_lights_the_indicator);
    RUN_TEST(a_cameras_availability_never_lights_the_indicator);
    RUN_TEST(a_turned_off_camera_function_never_lights_the_indicator);
    RUN_TEST(pairing_material_lost_is_attention);
    RUN_TEST(an_unknown_state_asks_for_attention);
    RUN_TEST(internal_fault_is_that_one_condition_alone);
    RUN_TEST(internal_fault_is_in_the_summary_and_named_separately);
    RUN_TEST(guidance_is_shared_where_the_chapter_shares_it);
    RUN_TEST(storage_degraded_names_both_documents_in_one_condition);
    return UNITY_END();
}
