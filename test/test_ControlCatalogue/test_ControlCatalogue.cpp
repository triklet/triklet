#include <unity.h>

#include "CameraMode.h"
#include "ConfigDefaults.h"
#include "ConfigValidate.h"
#include "ControlCatalogue.h"
#include "SetupRequest.h"

void setUp() {}
void tearDown() {}

static const uint16_t kVideo = cameraModeBit(CameraMode::Video);
static const uint16_t kPhoto = cameraModeBit(CameraMode::Photo);
static const uint16_t kBurst = cameraModeBit(CameraMode::Burst);

static const ControlAction kActions[] = {ControlAction::Record, ControlAction::Mode,
                                         ControlAction::SwitchCamera};
static const ControlKind kKinds[] = {ControlKind::Trigger, ControlKind::Switch, ControlKind::Selector};
static const ControlAction kNoAction = (ControlAction)kControlActions;

static void only_an_action_has_a_row()
{
    for (ControlAction a : kActions)
        TEST_ASSERT_NOT_NULL(controlRow(a));
    TEST_ASSERT_NULL(controlRow(kNoAction));
}

static void each_action_stores_its_own_control()
{
    BridgeConfig b;
    b.record.aux = 1;
    b.mode.aux = 2;
    b.switchCamera.aux = 3;
    const BridgeConfig &cb = b;
    TEST_ASSERT_EQUAL_UINT8(1, controlOf(cb, ControlAction::Record).aux);
    TEST_ASSERT_EQUAL_UINT8(2, controlOf(cb, ControlAction::Mode).aux);
    TEST_ASSERT_EQUAL_UINT8(3, controlOf(cb, ControlAction::SwitchCamera).aux);

    controlOf(b, ControlAction::Mode).aux = 7;
    TEST_ASSERT_EQUAL_UINT8(7, b.mode.aux);
    TEST_ASSERT_EQUAL_UINT8(1, controlOf(cb, kNoAction).aux);
}

static void the_names_are_the_page_keys()
{
    TEST_ASSERT_EQUAL_STRING("record", controlActionName(ControlAction::Record));
    TEST_ASSERT_EQUAL_STRING("mode", controlActionName(ControlAction::Mode));
    TEST_ASSERT_EQUAL_STRING("switchCamera", controlActionName(ControlAction::SwitchCamera));
    TEST_ASSERT_EQUAL_STRING("?", controlActionName(kNoAction));
}

// A product's kind picker numbers its options in this order, so it is a wire
// value and not only a display order.
static void the_kinds_are_offered_in_this_order()
{
    const ControlActionRow &r = *controlRow(ControlAction::Record);
    TEST_ASSERT_EQUAL_UINT8(2, r.kindCount);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)ControlKind::Trigger, (uint8_t)r.kinds[0]);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)ControlKind::Switch, (uint8_t)r.kinds[1]);

    const ControlActionRow &m = *controlRow(ControlAction::Mode);
    TEST_ASSERT_EQUAL_UINT8(2, m.kindCount);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)ControlKind::Trigger, (uint8_t)m.kinds[0]);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)ControlKind::Selector, (uint8_t)m.kinds[1]);

    const ControlActionRow &s = *controlRow(ControlAction::SwitchCamera);
    TEST_ASSERT_EQUAL_UINT8(1, s.kindCount);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)ControlKind::Trigger, (uint8_t)s.kinds[0]);
}

static void a_kind_is_permitted_where_its_row_lists_it()
{
    TEST_ASSERT_TRUE(kindPermittedFor(ControlKind::Trigger, ControlAction::Record));
    TEST_ASSERT_TRUE(kindPermittedFor(ControlKind::Switch, ControlAction::Record));
    TEST_ASSERT_FALSE(kindPermittedFor(ControlKind::Selector, ControlAction::Record));

    TEST_ASSERT_TRUE(kindPermittedFor(ControlKind::Trigger, ControlAction::Mode));
    TEST_ASSERT_FALSE(kindPermittedFor(ControlKind::Switch, ControlAction::Mode));
    TEST_ASSERT_TRUE(kindPermittedFor(ControlKind::Selector, ControlAction::Mode));

    TEST_ASSERT_TRUE(kindPermittedFor(ControlKind::Trigger, ControlAction::SwitchCamera));
    TEST_ASSERT_FALSE(kindPermittedFor(ControlKind::Switch, ControlAction::SwitchCamera));
    TEST_ASSERT_FALSE(kindPermittedFor(ControlKind::Selector, ControlAction::SwitchCamera));

    TEST_ASSERT_FALSE(kindPermittedFor(ControlKind::Trigger, kNoAction));
}

static void the_default_positions()
{
    const ControlConfig t = controlKindDefaults(ControlKind::Trigger, kVideo, 3);
    TEST_ASSERT_EQUAL_UINT16(1500, t.range.min);
    TEST_ASSERT_EQUAL_UINT16(2100, t.range.max);
    TEST_ASSERT_EQUAL_UINT8(3, t.aux);

    const ControlConfig one = controlKindDefaults(ControlKind::Selector, kVideo, 1);
    TEST_ASSERT_EQUAL_UINT16(1500, one.boundaryUs);
    TEST_ASSERT_TRUE(one.cycleLow);

    const ControlConfig two = controlKindDefaults(ControlKind::Selector, kVideo | kPhoto, 1);
    TEST_ASSERT_EQUAL_UINT16(1500, two.boundaryUs);

    const ControlConfig three = controlKindDefaults(ControlKind::Selector, kVideo | kPhoto | kBurst, 1);
    TEST_ASSERT_EQUAL_UINT16(1250, three.boundaryUs);
    TEST_ASSERT_EQUAL_UINT16(1750, three.boundary2Us);
}

static void every_position_is_written_whatever_the_kind()
{
    const ControlConfig t = controlKindDefaults(ControlKind::Trigger, kVideo | kPhoto | kBurst, 1);
    TEST_ASSERT_EQUAL_UINT16(1250, t.boundaryUs);
    TEST_ASSERT_EQUAL_UINT16(1750, t.boundary2Us);

    const ControlConfig s = controlKindDefaults(ControlKind::Selector, kVideo, 1);
    TEST_ASSERT_EQUAL_UINT16(1500, s.range.min);
    TEST_ASSERT_EQUAL_UINT16(2100, s.range.max);
}

static void fill_gives_an_unset_boundary_its_default()
{
    ControlConfig c;
    fillSelectorBoundaries(c, kVideo | kPhoto);
    TEST_ASSERT_EQUAL_UINT16(1500, c.boundaryUs);
    TEST_ASSERT_EQUAL_UINT16(1750, c.boundary2Us);

    ControlConfig d;
    fillSelectorBoundaries(d, kVideo | kPhoto | kBurst);
    TEST_ASSERT_EQUAL_UINT16(1250, d.boundaryUs);
    TEST_ASSERT_EQUAL_UINT16(1750, d.boundary2Us);
}

static void fill_leaves_a_set_boundary_alone()
{
    ControlConfig c;
    c.boundaryUs = 1400;
    fillSelectorBoundaries(c, kVideo | kPhoto | kBurst);
    TEST_ASSERT_EQUAL_UINT16(1400, c.boundaryUs);
    TEST_ASSERT_EQUAL_UINT16(1750, c.boundary2Us);

    c.boundary2Us = 1900;
    fillSelectorBoundaries(c, kVideo | kPhoto | kBurst);
    TEST_ASSERT_EQUAL_UINT16(1400, c.boundaryUs);
    TEST_ASSERT_EQUAL_UINT16(1900, c.boundary2Us);
}

static void the_defaults_pass_validation()
{
    const uint16_t modeSets[] = {kVideo, kVideo | kPhoto, kVideo | kPhoto | kBurst};
    for (ControlAction a : kActions)
    {
        for (ControlKind k : kKinds)
        {
            if (!kindPermittedFor(k, a))
                continue;
            for (uint16_t modes : modeSets)
            {
                ConfigDocument d = ConfigDefaults::make(PairSet());
                d.bridge.enabledModes = modes;
                controlOf(d.bridge, a) = controlKindDefaults(k, modes, 1);
                TEST_ASSERT_TRUE(ConfigValidate::check(d, PairSet()).ok);
            }
        }
    }
}

static void the_form_fields_follow_the_same_rows()
{
    BridgeConfig b;
    b.record.aux = 1;
    b.mode.aux = 2;
    b.switchCamera.aux = 3;
    ControlsFields f = ControlsFields::of(b);
    for (ControlAction a : kActions)
        TEST_ASSERT_EQUAL_UINT8(controlOf(b, a).aux, controlOf(f, a).aux);

    controlOf(f, ControlAction::SwitchCamera).aux = 9;
    TEST_ASSERT_EQUAL_UINT8(9, f.switchCamera.aux);
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(only_an_action_has_a_row);
    RUN_TEST(each_action_stores_its_own_control);
    RUN_TEST(the_names_are_the_page_keys);
    RUN_TEST(the_kinds_are_offered_in_this_order);
    RUN_TEST(a_kind_is_permitted_where_its_row_lists_it);
    RUN_TEST(the_default_positions);
    RUN_TEST(every_position_is_written_whatever_the_kind);
    RUN_TEST(fill_gives_an_unset_boundary_its_default);
    RUN_TEST(fill_leaves_a_set_boundary_alone);
    RUN_TEST(the_defaults_pass_validation);
    RUN_TEST(the_form_fields_follow_the_same_rows);
    return UNITY_END();
}
