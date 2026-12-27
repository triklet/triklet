#include <string.h>
#include <unity.h>

#include "ConfigDefaults.h"
#include "ConfigValidate.h"
#include "RangeEvaluator.h"

void setUp() {}
void tearDown() {}

namespace
{
PairSet twoPaired()
{
    PairSet s;
    for (uint8_t slot = 1; slot <= 2; slot++)
    {
        PairRecord &r = s.records[slot - 1];
        r.slot = slot;
        r.model = CameraModel::GoPro;
        r.bondLen = kCameraBondBytes;
        for (uint8_t i = 0; i < kCameraBondBytes; i++)
            r.bond[i] = (uint8_t)(slot + i);
    }
    return s;
}

ConfigReason reasonFor(const ConfigDocument &d, const PairSet &p)
{
    return ConfigValidate::check(d, p).reason;
}

} // namespace

void the_defaults_validate_against_the_set_they_were_built_from()
{
    const PairSet p = twoPaired();
    const ConfigDocument d = ConfigDefaults::make(p);
    const Verdict v = ConfigValidate::check(d, p);
    TEST_ASSERT_TRUE_MESSAGE(v.ok, "ConfigDefaults produced a document its own validator refuses");
    TEST_ASSERT_TRUE(PairValidate::check(p).ok);
}

void the_defaults_are_video_only_unassigned_and_named_by_slot()
{
    const ConfigDocument d = ConfigDefaults::make(twoPaired());
    TEST_ASSERT_EQUAL_UINT16(cameraModeBit(CameraMode::Video), d.bridge.enabledModes);
    TEST_ASSERT_TRUE(d.bridge.osdSend);
    TEST_ASSERT_TRUE(d.bridge.cameraFunction);
    TEST_ASSERT_EQUAL_STRING("triklet", d.bridge.setupSsid);
    TEST_ASSERT_FALSE(d.bridge.record.assigned());
    TEST_ASSERT_FALSE(d.bridge.mode.assigned());
    TEST_ASSERT_FALSE(d.bridge.switchCamera.assigned());
    TEST_ASSERT_EQUAL_STRING("CAM1", d.cameras[0].osdName);
    TEST_ASSERT_EQUAL_STRING("CAM2", d.cameras[1].osdName);
    TEST_ASSERT_EQUAL_UINT8(1, d.cameras[0].priorityRank);
    TEST_ASSERT_EQUAL_UINT8(2, d.cameras[1].priorityRank);
    TEST_ASSERT_EQUAL_UINT8(0, d.cameras[2].slot);
}

void a_default_control_needs_only_a_channel_to_be_committed()
{
    const PairSet p = twoPaired();
    ConfigDocument d = ConfigDefaults::make(p);
    TEST_ASSERT_EQUAL_UINT16(1500, d.bridge.record.range.min);
    TEST_ASSERT_EQUAL_UINT16(RangeEvaluator::kAxisMaxUs, d.bridge.record.range.max);

    d.bridge.record.aux = 1;
    d.bridge.switchCamera.aux = 2;
    TEST_ASSERT_TRUE_MESSAGE(ConfigValidate::checkDocument(d).ok,
                             "a default range on an assigned control was refused at load");
    TEST_ASSERT_TRUE_MESSAGE(ConfigValidate::check(d, p).ok,
                             "a default range on an assigned control was refused at commit");
}

void a_document_with_no_mode_enabled_is_refused()
{
    const PairSet p = twoPaired();
    ConfigDocument d = ConfigDefaults::make(p);
    d.bridge.enabledModes = 0;
    TEST_ASSERT_EQUAL((int)ConfigReason::NoModeEnabled, (int)reasonFor(d, p));
}

void only_the_three_canonical_modes_may_be_enabled()
{
    const PairSet p = twoPaired();
    ConfigDocument d = ConfigDefaults::make(p);

    d.bridge.enabledModes = (uint16_t)(cameraModeBit(CameraMode::Video) | cameraModeBit(CameraMode::Other));
    TEST_ASSERT_EQUAL((int)ConfigReason::NotAPilotMode, (int)reasonFor(d, p));

    d.bridge.enabledModes = cameraModeBit(CameraMode::Other);
    TEST_ASSERT_EQUAL((int)ConfigReason::NotAPilotMode, (int)reasonFor(d, p));

    d.bridge.enabledModes = (uint16_t)(cameraModeBit(CameraMode::Video) | 0x0100u);
    TEST_ASSERT_EQUAL((int)ConfigReason::NotAPilotMode, (int)reasonFor(d, p));

    d.bridge.enabledModes = (uint16_t)(cameraModeBit(CameraMode::Video) | cameraModeBit(CameraMode::Photo));
    TEST_ASSERT_TRUE(ConfigValidate::check(d, p).ok);
    d.bridge.enabledModes = cameraModeBit(CameraMode::Photo);
    TEST_ASSERT_TRUE(ConfigValidate::check(d, p).ok);
    d.bridge.enabledModes = cameraModeBit(CameraMode::Burst);
    TEST_ASSERT_TRUE(ConfigValidate::check(d, p).ok);
    d.bridge.enabledModes = (uint16_t)(cameraModeBit(CameraMode::Video) | cameraModeBit(CameraMode::Photo) |
                                       cameraModeBit(CameraMode::Burst));
    TEST_ASSERT_TRUE(ConfigValidate::check(d, p).ok);
}

void each_kind_is_refused_for_an_action_it_may_not_drive()
{
    const PairSet p = twoPaired();
    ConfigDocument d = ConfigDefaults::make(p);

    d.bridge.record.kind = ControlKind::Selector;
    d.bridge.record.aux = 1;
    TEST_ASSERT_EQUAL((int)ConfigReason::KindNotPermittedForAction, (int)reasonFor(d, p));

    d = ConfigDefaults::make(p);
    d.bridge.mode.kind = ControlKind::Switch;
    d.bridge.mode.aux = 1;
    TEST_ASSERT_EQUAL((int)ConfigReason::KindNotPermittedForAction, (int)reasonFor(d, p));

    d = ConfigDefaults::make(p);
    d.bridge.switchCamera.kind = ControlKind::Switch;
    d.bridge.switchCamera.aux = 1;
    TEST_ASSERT_EQUAL((int)ConfigReason::KindNotPermittedForAction, (int)reasonFor(d, p));

    d = ConfigDefaults::make(p);
    d.bridge.switchCamera.kind = ControlKind::Trigger;
    d.bridge.switchCamera.aux = 1;
    d.bridge.switchCamera.range = {1700, 2100};
    TEST_ASSERT_TRUE(ConfigValidate::check(d, p).ok);
}

void an_aux_beyond_the_sample_buffer_is_refused()
{
    const PairSet p = twoPaired();
    ConfigDocument d = ConfigDefaults::make(p);
    d.bridge.record.aux = 15;
    d.bridge.record.range = {1700, 2100};
    TEST_ASSERT_EQUAL((int)ConfigReason::AuxOutOfRange, (int)reasonFor(d, p));

    d.bridge.record.aux = 14;
    TEST_ASSERT_TRUE(ConfigValidate::check(d, p).ok);
}

void an_aux_past_the_host_s_channels_is_refused_unless_stored()
{
    const PairSet p = twoPaired();
    ConfigDocument stored = ConfigDefaults::make(p);
    stored.bridge.record.aux = 10;
    stored.bridge.record.range = {1700, 2100};
    TEST_ASSERT_TRUE(ConfigValidate::check(stored, p, &stored, 8).ok);

    ConfigDocument d = stored;
    d.bridge.mode.aux = 9;
    const Verdict v = ConfigValidate::check(d, p, &stored, 8);
    TEST_ASSERT_EQUAL((int)ConfigReason::AuxOutOfRange, (int)v.reason);
    TEST_ASSERT_EQUAL((int)ConfigField::ModeControl, (int)v.field);
    d.bridge.mode.aux = 8;
    TEST_ASSERT_TRUE(ConfigValidate::check(d, p, &stored, 8).ok);

    d.bridge.record.aux = 11;
    TEST_ASSERT_EQUAL((int)ConfigReason::AuxOutOfRange, (int)ConfigValidate::check(d, p, &stored, 8).reason);
    TEST_ASSERT_TRUE(ConfigValidate::checkDocument(d).ok);
}

void the_aux_rule_keeps_the_saved_channel_under_the_buffer_s_ceiling()
{
    TEST_ASSERT_TRUE(ConfigValidate::auxAllowed(0, 0, 4));
    TEST_ASSERT_TRUE(ConfigValidate::auxAllowed(4, 0, 4));
    TEST_ASSERT_FALSE(ConfigValidate::auxAllowed(5, 0, 4));
    TEST_ASSERT_FALSE(ConfigValidate::auxAllowed(9, 3, 8));
    TEST_ASSERT_TRUE(ConfigValidate::auxAllowed(10, 10, 8));
    TEST_ASSERT_TRUE(ConfigValidate::auxAllowed(ControlSample::kMaxAux, ControlSample::kMaxAux, 4));
    TEST_ASSERT_FALSE(ConfigValidate::auxAllowed(ControlSample::kMaxAux + 1, 0, ControlSample::kMaxAux));
}

void a_range_that_is_disordered_or_too_narrow_is_refused()
{
    const PairSet p = twoPaired();
    ConfigDocument d = ConfigDefaults::make(p);
    d.bridge.record.aux = 1;
    d.bridge.record.range = {2100, 1700};
    TEST_ASSERT_EQUAL((int)ConfigReason::RangeNotOrdered, (int)reasonFor(d, p));

    d.bridge.record.range = {1700, 1730};
    TEST_ASSERT_EQUAL((int)ConfigReason::RangeTooNarrow, (int)reasonFor(d, p));

    d.bridge.record.range = {1700, 1740};
    TEST_ASSERT_TRUE(ConfigValidate::check(d, p).ok);
}

void a_range_no_evaluated_value_can_enter_is_refused()
{
    const PairSet p = twoPaired();
    ConfigDocument d = ConfigDefaults::make(p);
    d.bridge.record.aux = 1;

    d.bridge.record.range = {100, 700};
    TEST_ASSERT_EQUAL((int)ConfigReason::RangeUnreachable, (int)reasonFor(d, p));
    d.bridge.record.range = {800, 899};
    TEST_ASSERT_EQUAL((int)ConfigReason::RangeUnreachable, (int)reasonFor(d, p));
    d.bridge.record.range = {2101, 2400};
    TEST_ASSERT_EQUAL((int)ConfigReason::RangeUnreachable, (int)reasonFor(d, p));

    d.bridge.record.range = {100, 1200};
    TEST_ASSERT_TRUE_MESSAGE(ConfigValidate::check(d, p).ok, "{100, 1200} was refused");
    d.bridge.record.range = {2000, 2400};
    TEST_ASSERT_TRUE_MESSAGE(ConfigValidate::check(d, p).ok, "{2000, 2400} was refused");

    d.bridge.record.range = {800, 900};
    TEST_ASSERT_EQUAL((int)ConfigReason::RangeUnreachable, (int)reasonFor(d, p));
    TEST_ASSERT_FALSE_MESSAGE(RangeEvaluator::canEnter({800, 900}), "{800, 900} can enter");
    d.bridge.record.range = {2100, 2400};
    TEST_ASSERT_EQUAL((int)ConfigReason::RangeUnreachable, (int)reasonFor(d, p));
    TEST_ASSERT_FALSE_MESSAGE(RangeEvaluator::canEnter({2100, 2400}), "{2100, 2400} can enter");

    d.bridge.record.range = {1700, 2100};
    TEST_ASSERT_TRUE_MESSAGE(ConfigValidate::check(d, p).ok, "{1700, 2100} was refused");
    d.bridge.record.range = {900, 1300};
    TEST_ASSERT_TRUE_MESSAGE(ConfigValidate::check(d, p).ok, "{900, 1300} was refused");
}

void an_unassigned_control_carries_geometry_nobody_reads()
{
    const PairSet p = twoPaired();
    ConfigDocument d = ConfigDefaults::make(p);
    d.bridge.record.aux = 0;
    d.bridge.record.range = {2100, 1700};
    TEST_ASSERT_TRUE_MESSAGE(ConfigValidate::check(d, p).ok,
                             "an Unassigned control was judged on geometry");
}

void the_setup_network_name_is_one_to_thirty_two_printable_characters()
{
    const PairSet p = twoPaired();
    ConfigDocument d = ConfigDefaults::make(p);

    d.bridge.setupSsid[0] = 0;
    TEST_ASSERT_EQUAL((int)ConfigReason::SsidLength, (int)reasonFor(d, p));

    for (uint8_t i = 0; i < kSetupSsidChars; i++)
        d.bridge.setupSsid[i] = 'a';
    d.bridge.setupSsid[kSetupSsidChars] = 0;
    TEST_ASSERT_TRUE(ConfigValidate::check(d, p).ok);

    d.bridge.setupSsid[3] = (char)0x0A;
    TEST_ASSERT_EQUAL((int)ConfigReason::SsidCharset, (int)reasonFor(d, p));
}

void an_osd_name_outside_its_alphabet_or_length_is_refused()
{
    const PairSet p = twoPaired();
    ConfigDocument d = ConfigDefaults::make(p);

    d.cameras[0].osdName[0] = 0;
    TEST_ASSERT_EQUAL((int)ConfigReason::OsdNameLength, (int)reasonFor(d, p));

    strcpy(d.cameras[0].osdName, "ca1");
    TEST_ASSERT_EQUAL((int)ConfigReason::OsdNameCharset, (int)reasonFor(d, p));

    strcpy(d.cameras[0].osdName, "A1");
    TEST_ASSERT_TRUE(ConfigValidate::check(d, p).ok);
}

void two_cameras_may_not_share_an_osd_name()
{
    const PairSet p = twoPaired();
    ConfigDocument d = ConfigDefaults::make(p);
    strcpy(d.cameras[0].osdName, "FRNT");
    strcpy(d.cameras[1].osdName, "FRNT");
    TEST_ASSERT_EQUAL((int)ConfigReason::OsdNameNotUnique, (int)reasonFor(d, p));
}

void camn_is_any_cameras_name()
{
    const PairSet p = twoPaired();
    ConfigDocument d = ConfigDefaults::make(p);
    strcpy(d.cameras[0].osdName, "CAM5");
    TEST_ASSERT_TRUE_MESSAGE(ConfigValidate::check(d, p).ok, "CAM5 on slot 1 was refused");

    strcpy(d.cameras[0].osdName, "FRNT");
    strcpy(d.cameras[1].osdName, "CAM1");
    TEST_ASSERT_TRUE_MESSAGE(ConfigValidate::check(d, p).ok, "CAM1 on slot 2 was refused");

    strcpy(d.cameras[0].osdName, "CAM1");
    TEST_ASSERT_EQUAL((int)ConfigReason::OsdNameNotUnique, (int)reasonFor(d, p));
}

void priority_ranks_are_unique_and_contiguous_from_one()
{
    const PairSet p = twoPaired();
    ConfigDocument d = ConfigDefaults::make(p);

    d.cameras[1].priorityRank = 1;
    TEST_ASSERT_EQUAL((int)ConfigReason::PriorityNotUnique, (int)reasonFor(d, p));

    d.cameras[1].priorityRank = 3;
    TEST_ASSERT_EQUAL((int)ConfigReason::PriorityNotContiguous, (int)reasonFor(d, p));

    d.cameras[1].priorityRank = 0;
    TEST_ASSERT_EQUAL((int)ConfigReason::PriorityNotContiguous, (int)reasonFor(d, p));
}

void a_configured_slot_the_set_does_not_hold_is_refused()
{
    const PairSet p = twoPaired();
    ConfigDocument d = ConfigDefaults::make(p);
    d.cameras[2].slot = 3;
    d.cameras[2].priorityRank = 3;
    strcpy(d.cameras[2].osdName, "CAM3");
    TEST_ASSERT_EQUAL((int)ConfigReason::SlotNotPaired, (int)reasonFor(d, p));
}

void an_entry_that_disagrees_with_its_index_is_refused()
{
    const PairSet p = twoPaired();
    ConfigDocument d = ConfigDefaults::make(p);
    d.cameras[0].slot = 2;
    const Verdict v = ConfigValidate::check(d, p);
    TEST_ASSERT_FALSE(v.ok);
    TEST_ASSERT_EQUAL((int)ConfigReason::SlotOutOfRange, (int)v.reason);
    TEST_ASSERT_EQUAL_UINT8(2, v.slot);
}

void a_pair_record_keeps_a_model_this_image_does_not_serve()
{
    PairSet p = twoPaired();
    p.records[0].model = (CameraModel)99;
    TEST_ASSERT_TRUE_MESSAGE(PairValidate::check(p).ok,
                             "an unknown model rejected the whole paired set");
}

void a_bond_of_an_impossible_length_is_refused()
{
    PairSet p = twoPaired();
    p.records[0].bondLen = 0;
    TEST_ASSERT_EQUAL((int)ConfigReason::BondLength, (int)PairValidate::check(p).reason);

    p.records[0].bondLen = kCameraBondBytes + 1;
    TEST_ASSERT_EQUAL((int)ConfigReason::BondLength, (int)PairValidate::check(p).reason);
}

void a_selector_boundary_that_leaves_a_region_unreachable_is_refused()
{
    const PairSet p = twoPaired();
    ConfigDocument d = ConfigDefaults::make(p);
    d.bridge.mode.kind = ControlKind::Selector;
    d.bridge.mode.aux = 1;

    const uint16_t refused[4] = {899, 910, 2091, 2101};
    for (uint8_t i = 0; i < 4; i++)
    {
        d.bridge.mode.boundaryUs = refused[i];
        TEST_ASSERT_EQUAL_MESSAGE((int)ConfigReason::BoundaryOutOfRange, (int)reasonFor(d, p),
                                  "a boundary leaving a region unreachable was accepted");
    }

    const uint16_t accepted[3] = {911, 1500, 2090};
    for (uint8_t i = 0; i < 3; i++)
    {
        d.bridge.mode.boundaryUs = accepted[i];
        TEST_ASSERT_TRUE_MESSAGE(ConfigValidate::check(d, p).ok, "a usable boundary was refused");
    }
}

void a_three_region_selector_is_ruled_on_both_boundaries()
{
    const PairSet p = twoPaired();
    ConfigDocument d = ConfigDefaults::make(p);
    d.bridge.mode.kind = ControlKind::Selector;
    d.bridge.mode.aux = 1;
    d.bridge.mode.boundaryUs = 1250;
    d.bridge.mode.boundary2Us = 2101;

    d.bridge.enabledModes = (uint16_t)(cameraModeBit(CameraMode::Video) | cameraModeBit(CameraMode::Photo));
    TEST_ASSERT_TRUE_MESSAGE(ConfigValidate::check(d, p).ok,
                             "a two-region Selector was refused for a boundary it does not read");

    d.bridge.enabledModes = (uint16_t)(d.bridge.enabledModes | cameraModeBit(CameraMode::Burst));
    TEST_ASSERT_EQUAL((int)ConfigReason::BoundaryOutOfRange, (int)reasonFor(d, p));

    d.bridge.mode.boundary2Us = 1750;
    TEST_ASSERT_TRUE(ConfigValidate::check(d, p).ok);

    d.bridge.mode.boundary2Us = (uint16_t)(1250 + 4 * RangeEvaluator::kDefaultHysteresisUs - 1);
    TEST_ASSERT_EQUAL((int)ConfigReason::BoundariesTooClose, (int)reasonFor(d, p));
    d.bridge.mode.boundary2Us = (uint16_t)(1250 + 4 * RangeEvaluator::kDefaultHysteresisUs);
    TEST_ASSERT_TRUE(ConfigValidate::check(d, p).ok);

    d.bridge.mode.boundary2Us = 1200;
    TEST_ASSERT_EQUAL((int)ConfigReason::BoundariesTooClose, (int)reasonFor(d, p));
}

void only_an_assigned_selector_is_judged_on_its_boundary()
{
    const PairSet p = twoPaired();
    ConfigDocument d = ConfigDefaults::make(p);

    TEST_ASSERT_EQUAL_UINT16(0, d.bridge.mode.boundaryUs);
    TEST_ASSERT_TRUE_MESSAGE(ConfigValidate::check(d, p).ok,
                             "a zero boundary nobody reads refused the defaults");

    d.bridge.record.aux = 1;
    d.bridge.record.range = {1700, 2100};
    TEST_ASSERT_EQUAL_UINT16(0, d.bridge.record.boundaryUs);
    TEST_ASSERT_TRUE_MESSAGE(ConfigValidate::check(d, p).ok,
                             "a Trigger was judged on a boundary it does not use");

    d.bridge.mode.kind = ControlKind::Selector;
    d.bridge.mode.aux = 0;
    d.bridge.mode.boundaryUs = 3000;
    TEST_ASSERT_TRUE_MESSAGE(ConfigValidate::check(d, p).ok,
                             "an Unassigned Selector was judged on its boundary");
}

void a_document_naming_an_unpaired_slot_is_intrinsically_valid()
{
    const PairSet p = twoPaired();
    ConfigDocument d = ConfigDefaults::make(p);
    d.cameras[2].slot = 3;
    d.cameras[2].priorityRank = 3;
    strcpy(d.cameras[2].osdName, "CAM3");

    TEST_ASSERT_TRUE_MESSAGE(ConfigValidate::checkDocument(d).ok,
                             "load's gate must take a document Reconcile can repair");
    TEST_ASSERT_EQUAL((int)ConfigReason::SlotNotPaired, (int)reasonFor(d, p));
}

void the_document_gate_still_refuses_an_intrinsic_defect()
{
    ConfigDocument d = ConfigDefaults::make(twoPaired());
    d.bridge.enabledModes = 0;
    TEST_ASSERT_EQUAL((int)ConfigReason::NoModeEnabled,
                      (int)ConfigValidate::checkDocument(d).reason);

    ConfigDocument e = ConfigDefaults::make(twoPaired());
    e.cameras[1].priorityRank = 3;
    TEST_ASSERT_EQUAL((int)ConfigReason::PriorityNotContiguous,
                      (int)ConfigValidate::checkDocument(e).reason);
}

ConfigDocument storedBeforeFixedAxis(const PairSet &p)
{
    ConfigDocument d = ConfigDefaults::make(p);
    d.bridge.record.kind = ControlKind::Switch;
    d.bridge.record.aux = 1;
    d.bridge.record.range = {2100, 2400};
    d.bridge.mode.kind = ControlKind::Selector;
    d.bridge.mode.aux = 2;
    d.bridge.mode.boundaryUs = 2095;
    return d;
}

void load_takes_geometry_the_fixed_axis_made_unreachable()
{
    const PairSet p = twoPaired();
    ConfigDocument d = storedBeforeFixedAxis(p);
    TEST_ASSERT_TRUE_MESSAGE(ConfigValidate::checkDocument(d).ok,
                             "load refused geometry the fixed axis made unreachable");
    TEST_ASSERT_EQUAL((int)ConfigReason::RangeUnreachable, (int)reasonFor(d, p));
    d.bridge.record.range = {1800, 2100};
    TEST_ASSERT_EQUAL((int)ConfigReason::BoundaryOutOfRange, (int)reasonFor(d, p));
}

void commit_judges_reachability_only_on_an_edited_control()
{
    const PairSet p = twoPaired();
    const ConfigDocument stored = storedBeforeFixedAxis(p);

    TEST_ASSERT_TRUE_MESSAGE(ConfigValidate::check(stored, p, &stored).ok,
                             "the stored document was refused against itself");

    ConfigDocument renamed = stored;
    strcpy(renamed.cameras[0].osdName, "LEFT");
    TEST_ASSERT_TRUE_MESSAGE(ConfigValidate::check(renamed, p, &stored).ok,
                             "a camera name was refused over an untouched control");

    ConfigDocument other = stored;
    other.bridge.switchCamera.kind = ControlKind::Trigger;
    other.bridge.switchCamera.aux = 3;
    other.bridge.switchCamera.range = {1800, 2100};
    TEST_ASSERT_TRUE_MESSAGE(ConfigValidate::check(other, p, &stored).ok,
                             "another control's edit was refused over an untouched one");

    other.bridge.mode.boundary2Us = 1750;
    TEST_ASSERT_TRUE_MESSAGE(ConfigValidate::check(other, p, &stored).ok,
                             "an unread second boundary counted as an edit");

    ConfigDocument edited = stored;
    edited.bridge.record.range = {2100, 2300};
    TEST_ASSERT_EQUAL((int)ConfigReason::RangeUnreachable,
                      (int)ConfigValidate::check(edited, p, &stored).reason);
    edited.bridge.record.range = {1800, 2100};
    TEST_ASSERT_TRUE_MESSAGE(ConfigValidate::check(edited, p, &stored).ok,
                             "the repair was refused over the untouched Selector");

    ConfigDocument modes = stored;
    modes.bridge.enabledModes = (uint16_t)(cameraModeBit(CameraMode::Video) | cameraModeBit(CameraMode::Photo));
    TEST_ASSERT_EQUAL((int)ConfigReason::BoundaryOutOfRange,
                      (int)ConfigValidate::check(modes, p, &stored).reason);

    TEST_ASSERT_EQUAL((int)ConfigReason::RangeUnreachable, (int)reasonFor(renamed, p));
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(the_defaults_validate_against_the_set_they_were_built_from);
    RUN_TEST(the_defaults_are_video_only_unassigned_and_named_by_slot);
    RUN_TEST(a_default_control_needs_only_a_channel_to_be_committed);
    RUN_TEST(a_document_with_no_mode_enabled_is_refused);
    RUN_TEST(only_the_three_canonical_modes_may_be_enabled);
    RUN_TEST(each_kind_is_refused_for_an_action_it_may_not_drive);
    RUN_TEST(an_aux_beyond_the_sample_buffer_is_refused);
    RUN_TEST(an_aux_past_the_host_s_channels_is_refused_unless_stored);
    RUN_TEST(the_aux_rule_keeps_the_saved_channel_under_the_buffer_s_ceiling);
    RUN_TEST(a_range_that_is_disordered_or_too_narrow_is_refused);
    RUN_TEST(a_range_no_evaluated_value_can_enter_is_refused);
    RUN_TEST(a_selector_boundary_that_leaves_a_region_unreachable_is_refused);
    RUN_TEST(only_an_assigned_selector_is_judged_on_its_boundary);
    RUN_TEST(an_unassigned_control_carries_geometry_nobody_reads);
    RUN_TEST(the_setup_network_name_is_one_to_thirty_two_printable_characters);
    RUN_TEST(an_osd_name_outside_its_alphabet_or_length_is_refused);
    RUN_TEST(two_cameras_may_not_share_an_osd_name);
    RUN_TEST(camn_is_any_cameras_name);
    RUN_TEST(priority_ranks_are_unique_and_contiguous_from_one);
    RUN_TEST(a_configured_slot_the_set_does_not_hold_is_refused);
    RUN_TEST(an_entry_that_disagrees_with_its_index_is_refused);
    RUN_TEST(a_pair_record_keeps_a_model_this_image_does_not_serve);
    RUN_TEST(a_bond_of_an_impossible_length_is_refused);
    RUN_TEST(a_document_naming_an_unpaired_slot_is_intrinsically_valid);
    RUN_TEST(a_three_region_selector_is_ruled_on_both_boundaries);
    RUN_TEST(the_document_gate_still_refuses_an_intrinsic_defect);
    RUN_TEST(load_takes_geometry_the_fixed_axis_made_unreachable);
    RUN_TEST(commit_judges_reachability_only_on_an_edited_control);
    return UNITY_END();
}
