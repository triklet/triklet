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

static void a_per_slot_condition_is_held_once_per_slot()
{
    Diagnostics d;
    d.raise(Condition::PairingIntegrity, CapabilityState::Failed, 1);
    d.raise(Condition::PairingIntegrity, CapabilityState::Failed, 3);
    TEST_ASSERT_EQUAL_UINT8(2, d.count());

    d.raise(Condition::PairingIntegrity, CapabilityState::Failed, 3);
    TEST_ASSERT_EQUAL_UINT8(2, d.count());

    const Diagnostics::Active *a = d.find(Condition::PairingIntegrity);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_EQUAL_UINT8(1, a->detail);
}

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

static void each_condition_carries_its_diagnostic_class()
{
    TEST_ASSERT_EQUAL(DiagClass::Communication, Diagnostics::classOf(Condition::FcNeverDetected));
    TEST_ASSERT_EQUAL(DiagClass::Communication, Diagnostics::classOf(Condition::FcStoppedAnswering));

    TEST_ASSERT_EQUAL(DiagClass::ProtocolCompatibility,
                      Diagnostics::classOf(Condition::FcUnsupportedVariant));
    TEST_ASSERT_EQUAL(DiagClass::ProtocolCompatibility,
                      Diagnostics::classOf(Condition::FcUnsupportedVersion));

    TEST_ASSERT_EQUAL(DiagClass::ServiceDegraded, Diagnostics::classOf(Condition::OsdUnavailable));
    TEST_ASSERT_EQUAL(DiagClass::ServiceDegraded, Diagnostics::classOf(Condition::NoRcData));
    TEST_ASSERT_EQUAL(DiagClass::ServiceDegraded,
                      Diagnostics::classOf(Condition::ActiveCameraOffline));

    TEST_ASSERT_EQUAL(DiagClass::SystemConfiguration, Diagnostics::classOf(Condition::ConfigReset));
    TEST_ASSERT_EQUAL(DiagClass::SystemConfiguration,
                      Diagnostics::classOf(Condition::StorageDegraded));
    TEST_ASSERT_EQUAL(DiagClass::SystemConfiguration, Diagnostics::classOf(Condition::InternalFault));
}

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

static void the_fc_conditions_ask_for_attention()
{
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

static void an_unsupported_camera_model_never_lights_the_indicator()
{
    Diagnostics d;
    d.raise(Condition::CameraModelUnsupported, CapabilityState::Unsupported, 2);

    TEST_ASSERT_TRUE(d.active(Condition::CameraModelUnsupported));
    TEST_ASSERT_FALSE(d.attentionRequired());
}

static void a_cameras_availability_never_lights_the_indicator()
{
    Diagnostics d;
    d.raise(Condition::NoCameraDetectable, CapabilityState::Failed);
    d.raise(Condition::ActiveCameraOffline, CapabilityState::Failed, 1);
    TEST_ASSERT_TRUE(d.active(Condition::NoCameraDetectable));
    TEST_ASSERT_TRUE(d.active(Condition::ActiveCameraOffline));
    TEST_ASSERT_FALSE(d.attentionRequired());

    Diagnostics f;
    f.raise(Condition::ActiveCameraOffline, CapabilityState::Unknown);
    TEST_ASSERT_FALSE(f.attentionRequired());
}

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

static void pairing_material_lost_is_attention()
{
    Diagnostics d;
    d.raise(Condition::PairingIntegrity, CapabilityState::Failed, 1);
    TEST_ASSERT_TRUE(d.attentionRequired());
}

static void an_unknown_state_asks_for_attention()
{
    Diagnostics d;
    d.raise(Condition::NoRcData, CapabilityState::Unknown);
    TEST_ASSERT_TRUE(d.attentionRequired());
}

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

static void internal_fault_is_in_the_summary_and_named_separately()
{
    Diagnostics d;
    d.raise(Condition::InternalFault, CapabilityState::Failed);

    TEST_ASSERT_EQUAL_UINT8(1, d.count());
    TEST_ASSERT_TRUE(d.attentionRequired());
    TEST_ASSERT_TRUE(d.internalFault());
}

static void guidance_is_shared_where_the_chapter_shares_it()
{
    TEST_ASSERT_EQUAL(GuidanceId::ShowDetectedAndSupported,
                      Diagnostics::guidanceFor(Condition::FcUnsupportedVariant));
    TEST_ASSERT_EQUAL(GuidanceId::ShowDetectedAndSupported,
                      Diagnostics::guidanceFor(Condition::FcUnsupportedVersion));

    TEST_ASSERT_EQUAL(GuidanceId::EnableMspOnThisUart,
                      Diagnostics::guidanceFor(Condition::FcNeverDetected));
    TEST_ASSERT_EQUAL(GuidanceId::CheckFcPowerAndTheLink,
                      Diagnostics::guidanceFor(Condition::FcStoppedAnswering));

    TEST_ASSERT_EQUAL(GuidanceId::None, Diagnostics::guidanceFor(Condition::StorageDegraded));
    TEST_ASSERT_EQUAL(GuidanceId::None, Diagnostics::guidanceFor(Condition::ActiveCameraOffline));
}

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

static void two_sets_are_equal_by_content_and_not_by_order()
{
    Diagnostics a;
    a.raise(Condition::ConfigReset, CapabilityState::Failed);
    a.raise(Condition::PairingIntegrity, CapabilityState::Failed, 2);

    Diagnostics b;
    b.raise(Condition::PairingIntegrity, CapabilityState::Failed, 2);
    b.raise(Condition::ConfigReset, CapabilityState::Failed);
    TEST_ASSERT_TRUE(a == b);

    b.raise(Condition::PairingIntegrity, CapabilityState::Failed, 3);
    TEST_ASSERT_TRUE(a != b);

    Diagnostics c;
    c.raise(Condition::ConfigReset, CapabilityState::Unknown);
    c.raise(Condition::PairingIntegrity, CapabilityState::Failed, 2);
    TEST_ASSERT_TRUE(a != c);

    Diagnostics d;
    d.raise(Condition::ConfigReset, CapabilityState::Failed);
    d.raise(Condition::PairingIntegrity, CapabilityState::Failed, 5);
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
