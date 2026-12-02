// The Setup forms' numeric fields at their bounds: each takes its maximum and
// refuses one more, a refused value leaves the field as it was, and a boolean
// has four spellings and no others.

#include <initializer_list>
#include <stdint.h>
#include <stdio.h>

#include <unity.h>

#include "CamerasForm.h"
#include "ControlSample.h"
#include "ControlsForm.h"
#include "SetupForms.h"
#include "SetupRequest.h"

void setUp() {}
void tearDown() {}

namespace
{

// A number as the page posts it.
struct Decimal
{
    char text[24];

    explicit Decimal(unsigned long v) { snprintf(text, sizeof text, "%lu", v); }
};

// The Controls form's key for one field of one control: "<action>.<field>".
struct ControlKey
{
    char text[32];

    ControlKey(ControlAction a, const char *field) { snprintf(text, sizeof text, "%s.%s", controlActionName(a), field); }
};

void the_modes_and_every_microsecond_field_take_65535_and_refuse_65536()
{
    ControlsForm f;
    TEST_ASSERT_TRUE(f.set("modes", "65535"));
    TEST_ASSERT_FALSE(f.set("modes", "65536"));
    for (uint8_t a = 0; a < kControlActions; a++)
    {
        for (const char *field : {"min", "max", "boundary", "boundary2"})
        {
            const ControlKey key((ControlAction)a, field);
            TEST_ASSERT_TRUE_MESSAGE(f.set(key.text, "65535"), key.text);
            TEST_ASSERT_FALSE_MESSAGE(f.set(key.text, "65536"), key.text);
        }
    }

    // Each field holds what was taken; a 65536 taken would read 0.
    const ControlsFields &c = f.fields();
    TEST_ASSERT_EQUAL_UINT16(0xFFFF, c.enabledModes);
    for (uint8_t a = 0; a < kControlActions; a++)
    {
        const ControlConfig &ctl = controlOf(c, (ControlAction)a);
        const char *name = controlActionName((ControlAction)a);
        TEST_ASSERT_EQUAL_UINT16_MESSAGE(0xFFFF, ctl.range.min, name);
        TEST_ASSERT_EQUAL_UINT16_MESSAGE(0xFFFF, ctl.range.max, name);
        TEST_ASSERT_EQUAL_UINT16_MESSAGE(0xFFFF, ctl.boundaryUs, name);
        TEST_ASSERT_EQUAL_UINT16_MESSAGE(0xFFFF, ctl.boundary2Us, name);
    }
}

void each_controls_aux_takes_the_highest_aux_and_refuses_one_more()
{
    const Decimal last(ControlSample::kMaxAux);
    const Decimal beyond(ControlSample::kMaxAux + 1ul);
    ControlsForm f;
    for (uint8_t a = 0; a < kControlActions; a++)
    {
        const ControlKey key((ControlAction)a, "aux");
        TEST_ASSERT_TRUE_MESSAGE(f.set(key.text, last.text), key.text);
        TEST_ASSERT_FALSE_MESSAGE(f.set(key.text, beyond.text), key.text);
        TEST_ASSERT_EQUAL_UINT8_MESSAGE(ControlSample::kMaxAux, controlOf(f.fields(), (ControlAction)a).aux, key.text);
    }
}

void a_number_that_would_wrap_to_zero_is_refused()
{
    // 2^64, which an unsigned long of either width wraps to zero.
    const char *const kWraps = "18446744073709551616";
    ControlsForm f;
    TEST_ASSERT_TRUE(f.set("record.min", "1600"));
    TEST_ASSERT_TRUE(f.set("record.aux", "2"));
    TEST_ASSERT_FALSE(f.set("record.min", kWraps));
    TEST_ASSERT_FALSE(f.set("record.aux", kWraps));
    TEST_ASSERT_FALSE(f.set("modes", kWraps));
    TEST_ASSERT_EQUAL_UINT16(1600, f.fields().record.range.min);
    TEST_ASSERT_EQUAL_UINT8(2, f.fields().record.aux);
}

void a_camera_row_and_a_rank_run_from_one_to_eight()
{
    CamerasForm f;
    TEST_ASSERT_TRUE(f.set("name8", "Rear"));
    TEST_ASSERT_TRUE(f.set("osd8", "rear"));
    TEST_ASSERT_TRUE(f.set("rank8", "8"));
    TEST_ASSERT_TRUE(f.complete());

    const CameraFields &last = f.fields().slots[7];
    TEST_ASSERT_TRUE(last.present);
    TEST_ASSERT_EQUAL_STRING("Rear", last.cameraName);
    TEST_ASSERT_EQUAL_STRING("REAR", last.osdName);
    TEST_ASSERT_EQUAL_UINT8(8, last.priorityRank);

    TEST_ASSERT_FALSE(f.set("rank8", "9"));
    TEST_ASSERT_FALSE(f.set("rank8", "0"));
    TEST_ASSERT_EQUAL_UINT8(8, last.priorityRank);
    TEST_ASSERT_TRUE(f.set("rank8", "1"));
    TEST_ASSERT_EQUAL_UINT8(1, last.priorityRank);

    // "1" is a name, an OSD name and a rank, so it is the row that is refused.
    for (const char *key : {"name0", "osd0", "rank0", "name9", "osd9", "rank9"})
    {
        TEST_ASSERT_FALSE_MESSAGE(f.set(key, "1"), key);
    }
}

void a_form_boolean_has_four_spellings_and_no_others()
{
    bool v = false;
    TEST_ASSERT_TRUE(parseFormBool("true", v));
    TEST_ASSERT_TRUE(v);
    TEST_ASSERT_TRUE(parseFormBool("false", v));
    TEST_ASSERT_FALSE(v);
    TEST_ASSERT_TRUE(parseFormBool("1", v));
    TEST_ASSERT_TRUE(v);
    TEST_ASSERT_TRUE(parseFormBool("0", v));
    TEST_ASSERT_FALSE(v);

    // Refused, and the value left as it was, whichever it was.
    for (const char *text : {"", "TRUE", "True", "False", "yes", "no", "on", "off", "2", "-1", "01", "10", "t", "truee", " true", "true ", "1 "})
    {
        v = true;
        TEST_ASSERT_FALSE_MESSAGE(parseFormBool(text, v), text);
        TEST_ASSERT_TRUE_MESSAGE(v, text);
        v = false;
        TEST_ASSERT_FALSE_MESSAGE(parseFormBool(text, v), text);
        TEST_ASSERT_FALSE_MESSAGE(v, text);
    }
    TEST_ASSERT_FALSE(parseFormBool(nullptr, v));
}

void cycle_low_takes_the_digits_as_it_takes_the_words()
{
    ControlsForm f;
    TEST_ASSERT_TRUE(f.fields().mode.cycleLow);
    TEST_ASSERT_TRUE(f.set("mode.cycleLow", "0"));
    TEST_ASSERT_FALSE(f.fields().mode.cycleLow);
    TEST_ASSERT_FALSE(f.set("mode.cycleLow", "2"));
    TEST_ASSERT_FALSE(f.fields().mode.cycleLow);
    TEST_ASSERT_TRUE(f.set("mode.cycleLow", "1"));
    TEST_ASSERT_TRUE(f.fields().mode.cycleLow);
}

void a_candidate_id_takes_address_types_zero_to_three()
{
    PairForm f;
    TEST_ASSERT_TRUE(f.set("id", "e61020304050-0"));
    TEST_ASSERT_EQUAL_UINT8(0, f.value().type);
    TEST_ASSERT_TRUE(f.set("id", "e61020304050-3"));
    TEST_ASSERT_EQUAL_UINT8(3, f.value().type);
    TEST_ASSERT_FALSE(f.set("id", "e61020304050-4"));
    TEST_ASSERT_EQUAL_UINT8(3, f.value().type);
}

} // namespace

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(the_modes_and_every_microsecond_field_take_65535_and_refuse_65536);
    RUN_TEST(each_controls_aux_takes_the_highest_aux_and_refuses_one_more);
    RUN_TEST(a_number_that_would_wrap_to_zero_is_refused);
    RUN_TEST(a_camera_row_and_a_rank_run_from_one_to_eight);
    RUN_TEST(a_form_boolean_has_four_spellings_and_no_others);
    RUN_TEST(cycle_low_takes_the_digits_as_it_takes_the_words);
    RUN_TEST(a_candidate_id_takes_address_types_zero_to_three);
    return UNITY_END();
}
