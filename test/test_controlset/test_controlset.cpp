// ControlSet with all three kinds: the evaluator each action's stored kind
// asks for, the events each produces, Save Changes re-baselining only the
// control it changed, and Switch Camera re-baselining every live one.
//
// kindPermittedFor()'s table decides which kinds an action may take (Record:
// Switch or Trigger; Mode: Selector or Trigger; Switch Camera: Trigger), so a
// stored Switch WORKS on Record and is inert on an action the table does not
// give it.

#include <unity.h>

#include "ControlSet.h"

void setUp() {}
void tearDown() {}

namespace
{

const uint16_t kOut = 1000;
const uint16_t kIn = 1900;
const uint16_t kBoundary = 1500;

// Long enough that the 400 ms minimum-interval window never swallows the
// second edge of a pair: 12 samples at 20 Hz is 600 ms. An on-then-off inside
// the window sends the start and LOSES the stop, so a test that moved faster
// than this would be measuring the spacing, not the kind.
const int kSettled = 12;

ControlSample sampleOf(uint16_t aux1, uint16_t aux2 = kOut)
{
    ControlSample s;
    s.count = 8;
    s.valid = true;
    s.epoch = 1;
    for (uint16_t &v : s.values)
        v = 1500;
    s.values[4] = aux1;
    s.values[5] = aux2;
    return s;
}

ControlConfig triggerOn(uint8_t aux, ControlKind kind = ControlKind::Trigger)
{
    ControlConfig c;
    c.kind = kind;
    c.aux = aux;
    c.range = {1700, 2100};
    return c;
}

// The Selector's regions come from the global enabled set, so a
// case that reads a region's mode enables the modes it names.
const uint16_t kVideoAndPhoto =
    cameraModeBit(CameraMode::Video) | cameraModeBit(CameraMode::Photo);

ControlConfig selectorOn(uint8_t aux, bool cycleLow = true, uint16_t boundaryUs = kBoundary)
{
    ControlConfig c;
    c.kind = ControlKind::Selector;
    c.aux = aux;
    c.boundaryUs = boundaryUs;
    c.cycleLow = cycleLow;
    return c;
}

// n samples at 20 Hz. `out` receives the event each action's control produced
// over the run, or None. Every kind here emits at most one event per crossing,
// so a later None never erases an earlier event.
//
// ALL THREE are filled, which is ControlSet::update()'s own shape: exclusivity
// -- this action fired and the others did not -- is a property of ONE run, and
// asserting it across two runs would not say it.
void feed(ControlSet &set, const ControlSample &s, int n, uint32_t &t,
          ControlEvent out[ControlSet::kActions])
{
    for (uint8_t a = 0; a < ControlSet::kActions; a++)
    {
        out[a] = ControlEvent();
    }
    for (int i = 0; i < n; i++)
    {
        ControlEvent ev[ControlSet::kActions];
        set.update(s, t, ev);
        for (uint8_t a = 0; a < ControlSet::kActions; a++)
        {
            if (ev[a].kind != ControlEventKind::None)
                out[a] = ev[a];
        }
        t += 50;
    }
}

// The same run where only one action is under test.
ControlEvent feedAction(ControlSet &set, const ControlSample &s, int n, uint32_t &t,
                        ControlAction a)
{
    ControlEvent out[ControlSet::kActions];
    feed(set, s, n, t, out);
    return out[(uint8_t)a];
}

} // namespace

static void an_assigned_trigger_presses_its_own_action_only()
{
    BridgeConfig b;
    b.record = triggerOn(1);
    b.mode = triggerOn(2);
    ControlSet set;
    set.configure(b);

    uint32_t t = 0;
    ControlEvent ev[ControlSet::kActions];

    feed(set, sampleOf(kOut), 3, t, ev);
    TEST_ASSERT_EQUAL(ControlEventKind::None, ev[(uint8_t)ControlAction::Record].kind);

    // AUX 1 enters its range while AUX 2 stays out of its own. Both actions are
    // read from the SAME run, which is what makes this exclusivity rather than
    // two unrelated observations.
    feed(set, sampleOf(kIn), 3, t, ev);
    TEST_ASSERT_EQUAL(ControlEventKind::Press, ev[(uint8_t)ControlAction::Record].kind);
    TEST_ASSERT_EQUAL(ControlEventKind::None, ev[(uint8_t)ControlAction::Mode].kind);
    TEST_ASSERT_EQUAL(ControlEventKind::None, ev[(uint8_t)ControlAction::SwitchCamera].kind);

    // Holding does not repeat.
    feed(set, sampleOf(kIn), 10, t, ev);
    TEST_ASSERT_EQUAL(ControlEventKind::None, ev[(uint8_t)ControlAction::Record].kind);
}

static void an_unassigned_control_never_emits()
{
    BridgeConfig b; // every control unassigned
    ControlSet set;
    set.configure(b);

    uint32_t t = 0;
    ControlEvent ev[ControlSet::kActions];

    feed(set, sampleOf(kOut, kOut), 3, t, ev);
    feed(set, sampleOf(kIn, kIn), 3, t, ev);
    for (uint8_t a = 0; a < ControlSet::kActions; a++)
    {
        TEST_ASSERT_EQUAL(ControlEventKind::None, ev[a].kind);
    }
}

// Record as a Switch, through the set: Record's stored Switch is built and its
// two edges reach the caller.
static void a_record_switch_enters_and_leaves()
{
    BridgeConfig b;
    b.record = triggerOn(1, ControlKind::Switch);
    ControlSet set;
    set.configure(b);

    uint32_t t = 0;
    feedAction(set, sampleOf(kOut), 3, t, ControlAction::Record);
    TEST_ASSERT_EQUAL(ControlEventKind::Enter,
                      feedAction(set, sampleOf(kIn), kSettled, t, ControlAction::Record).kind);
    TEST_ASSERT_EQUAL(ControlEventKind::Leave,
                      feedAction(set, sampleOf(kOut), kSettled, t, ControlAction::Record).kind);
    // Staying on either side sends nothing more.
    TEST_ASSERT_EQUAL(ControlEventKind::None,
                      feedAction(set, sampleOf(kOut), kSettled, t, ControlAction::Record).kind);
}

// The Selector mapping, through the set: the region entered names the mode.
// cycleLow puts Video below the boundary, so crossing UP is Photo and crossing
// back is Video.
static void a_mode_selector_names_the_region_entered()
{
    BridgeConfig b;
    b.mode = selectorOn(2);
    b.enabledModes = kVideoAndPhoto;
    ControlSet set;
    set.configure(b);

    uint32_t t = 0;
    feedAction(set, sampleOf(kOut, kOut), 3, t, ControlAction::Mode);

    const ControlEvent up = feedAction(set, sampleOf(kOut, kIn), kSettled, t, ControlAction::Mode);
    TEST_ASSERT_EQUAL(ControlEventKind::Region, up.kind);
    TEST_ASSERT_EQUAL(CameraMode::Photo, up.region);

    const ControlEvent down = feedAction(set, sampleOf(kOut, kOut), kSettled, t, ControlAction::Mode);
    TEST_ASSERT_EQUAL(ControlEventKind::Region, down.kind);
    TEST_ASSERT_EQUAL(CameraMode::Video, down.region);

    // Remaining within the region generates no repeated command.
    TEST_ASSERT_EQUAL(ControlEventKind::None,
                      feedAction(set, sampleOf(kOut, kOut), kSettled, t, ControlAction::Mode).kind);
}

// The orientation swaps which mode is which side, and nothing else.
static void the_selector_orientation_swaps_the_regions()
{
    BridgeConfig b;
    b.mode = selectorOn(2, /*cycleLow=*/false);
    b.enabledModes = kVideoAndPhoto;
    ControlSet set;
    set.configure(b);

    uint32_t t = 0;
    feedAction(set, sampleOf(kOut, kOut), 3, t, ControlAction::Mode);
    const ControlEvent up = feedAction(set, sampleOf(kOut, kIn), kSettled, t, ControlAction::Mode);
    TEST_ASSERT_EQUAL(ControlEventKind::Region, up.kind);
    TEST_ASSERT_EQUAL(CameraMode::Video, up.region);
}

// A Selector's regions are the global enabled set's, so ticking
// Burst is a change to the Mode control -- it gains a region and is re-baselined
// -- while the Record control, which reads no mode, is left alone.
static void enabling_a_third_mode_gives_the_selector_a_third_region()
{
    BridgeConfig b;
    b.enabledModes = kVideoAndPhoto;
    b.mode = selectorOn(2, true, 1250);
    b.mode.boundary2Us = 1750;
    ControlSet set;
    set.configure(b);

    uint32_t t = 0;
    feedAction(set, sampleOf(kOut, 2000), kSettled, t, ControlAction::Mode);
    ControlReading r;
    TEST_ASSERT_TRUE(set.reading(ControlAction::Mode, r));
    TEST_ASSERT_EQUAL_UINT8(1, r.edges);

    b.enabledModes = kVideoAndPhoto | cameraModeBit(CameraMode::Burst);
    set.configure(b);
    TEST_ASSERT_TRUE(set.reading(ControlAction::Mode, r));
    TEST_ASSERT_EQUAL_UINT8(2, r.edges);
    TEST_ASSERT_FALSE_MESSAGE(r.baselined, "a layout change did not re-baseline the Selector");

    // Adopted at the top with nothing sent; the middle is Photo, the top Burst.
    TEST_ASSERT_EQUAL(ControlEventKind::None,
                      feedAction(set, sampleOf(kOut, 2000), kSettled, t, ControlAction::Mode).kind);
    ControlEvent ev = feedAction(set, sampleOf(kOut, 1500), kSettled, t, ControlAction::Mode);
    TEST_ASSERT_EQUAL(CameraMode::Photo, ev.region);
    ev = feedAction(set, sampleOf(kOut, 2000), kSettled, t, ControlAction::Mode);
    TEST_ASSERT_EQUAL(CameraMode::Burst, ev.region);
}

// The permitted-kinds table is the authority, and a document that gets past
// it anyway is held unassigned rather than coerced: a Selector is Change
// Mode's alone, so one stored against Record drives nothing.
static void a_kind_its_action_may_not_take_is_held_unassigned()
{
    BridgeConfig b;
    b.record = selectorOn(1);                           // refused: Selector drives Mode only
    b.switchCamera = triggerOn(2, ControlKind::Switch); // refused: Trigger only
    ControlSet set;
    set.configure(b);

    uint32_t t = 0;
    feedAction(set, sampleOf(kOut, kOut), 3, t, ControlAction::Record);
    TEST_ASSERT_EQUAL(ControlEventKind::None,
                      feedAction(set, sampleOf(kIn, kIn), kSettled, t, ControlAction::Record).kind);
    TEST_ASSERT_EQUAL(ControlEventKind::None,
                      feedAction(set, sampleOf(kIn, kIn), kSettled, t, ControlAction::SwitchCamera).kind);
}

// The re-baseline on Save Changes: the same document configured again leaves
// a latch alone, so a control held in range does not press when it is
// re-applied; a changed range re-baselines, and entering it under the new
// range is no edge.
static void only_a_changed_control_is_re_baselined()
{
    BridgeConfig b;
    b.record = triggerOn(1);
    ControlSet set;
    set.configure(b);

    uint32_t t = 0;
    feedAction(set, sampleOf(kOut), 3, t, ControlAction::Record);
    set.configure(b);
    TEST_ASSERT_EQUAL(ControlEventKind::Press,
                      feedAction(set, sampleOf(kIn), 3, t, ControlAction::Record).kind);

    feedAction(set, sampleOf(kOut), 10, t, ControlAction::Record);
    b.record.range = {1800, 2100};
    set.configure(b);
    TEST_ASSERT_EQUAL(ControlEventKind::None,
                      feedAction(set, sampleOf(kIn), 3, t, ControlAction::Record).kind);
}

// A change of KIND is always a change, so the newly chosen evaluator is
// baselined from the current position and the crossing that was already made
// does not replay through it.
static void changing_the_kind_re_baselines()
{
    BridgeConfig b;
    b.record = triggerOn(1);
    ControlSet set;
    set.configure(b);

    uint32_t t = 0;
    feedAction(set, sampleOf(kOut), 3, t, ControlAction::Record);
    feedAction(set, sampleOf(kIn), kSettled, t, ControlAction::Record); // pressed, now held inside

    b.record.kind = ControlKind::Switch;
    set.configure(b);
    // Adopted inside its range having commanded nothing.
    TEST_ASSERT_EQUAL(ControlEventKind::None,
                      feedAction(set, sampleOf(kIn), kSettled, t, ControlAction::Record).kind);
    // The first crossing away from that baseline is real.
    TEST_ASSERT_EQUAL(ControlEventKind::Leave,
                      feedAction(set, sampleOf(kOut), kSettled, t, ControlAction::Record).kind);
}

// After Switch Camera every live control re-baselines, so one held in
// range emits nothing, and a later entry is an event again.
static void rebaseline_consumes_a_control_held_in_range()
{
    BridgeConfig b;
    b.record = triggerOn(1);
    b.switchCamera = triggerOn(2);
    ControlSet set;
    set.configure(b);

    uint32_t t = 0;
    feedAction(set, sampleOf(kOut, kOut), 3, t, ControlAction::Record);
    feedAction(set, sampleOf(kOut, kIn), 10, t, ControlAction::SwitchCamera);
    set.rebaseline();
    TEST_ASSERT_EQUAL(ControlEventKind::None,
                      feedAction(set, sampleOf(kOut, kIn), 10, t, ControlAction::SwitchCamera).kind);
    feedAction(set, sampleOf(kOut, kOut), 3, t, ControlAction::SwitchCamera);
    TEST_ASSERT_EQUAL(ControlEventKind::Press,
                      feedAction(set, sampleOf(kOut, kIn), 3, t, ControlAction::SwitchCamera).kind);
}

// The latch, which Setup's live control monitor reads, and which an unassigned
// action does not have at all.
static void the_latch_is_readable_per_action()
{
    BridgeConfig b;
    b.record = triggerOn(1);
    ControlSet set;
    set.configure(b);

    ControlReading r;
    uint32_t t = 0;
    feedAction(set, sampleOf(kOut), 3, t, ControlAction::Record);
    TEST_ASSERT_TRUE(set.reading(ControlAction::Record, r));
    TEST_ASSERT_FALSE(r.active);
    feedAction(set, sampleOf(kIn), 3, t, ControlAction::Record);
    TEST_ASSERT_TRUE(set.reading(ControlAction::Record, r));
    TEST_ASSERT_TRUE(r.active);
    TEST_ASSERT_FALSE_MESSAGE(set.reading(ControlAction::Mode, r),
                              "an unassigned action answered with a reading");
}

// The monitor's whole reading, and the reason it is taken from the evaluator
// rather than from ControlConfig: a Selector's edge is its boundary and an
// open top, which is nothing the document stores. A monitor built from the
// document would show the Selector's untouched `range` and be wrong about
// every threshold it displayed.
static void the_reading_comes_from_the_evaluator_not_the_document()
{
    BridgeConfig b;
    b.record = triggerOn(1);
    b.mode = selectorOn(2);
    ControlSet set;
    set.configure(b);

    ControlReading rec;
    TEST_ASSERT_TRUE(set.reading(ControlAction::Record, rec));
    TEST_ASSERT_EQUAL_UINT32(1710u, rec.thresholds.enterFrom);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(RangeEvaluator::kOpen, rec.thresholds.enterTo,
                                     "a range drawn to the ceiling reported a closed top");

    // kBoundary + the hysteresis, and an open top. selectorOn() never sets a
    // range, so this Selector's ControlConfig carries kDefaultControlRange: a
    // monitor built from the document would publish that range's low edge.
    // The first number can only have come from the evaluator's own edge.
    ControlReading sel;
    TEST_ASSERT_TRUE(set.reading(ControlAction::Mode, sel));
    TEST_ASSERT_EQUAL_UINT32_MESSAGE((uint32_t)kBoundary + 10u, sel.thresholds.enterFrom,
                                     "the Selector was read from the range its document stores");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(RangeEvaluator::kOpen, sel.thresholds.enterTo,
                                     "the Selector's high region reported a top");

    // An action with no control is ANSWERED as one, not flattened into a
    // reading of zeros that would render as a control resting at the floor.
    ControlReading none;
    TEST_ASSERT_FALSE(set.reading(ControlAction::SwitchCamera, none));
}

// Until a qualified sample establishes the latch, `active` is a
// default and says nothing about where the pilot's switch is. That is a
// different statement from the monitor's NO RC DATA, so the reading carries it
// separately and the monitor can show it as its own state.
static void a_control_reads_as_not_yet_baselined_until_it_qualifies()
{
    BridgeConfig b;
    b.record = triggerOn(1);
    ControlSet set;
    set.configure(b);

    ControlReading r;
    TEST_ASSERT_TRUE(set.reading(ControlAction::Record, r));
    TEST_ASSERT_FALSE_MESSAGE(r.baselined, "a control claimed a baseline before any sample");

    uint32_t t = 0;
    feedAction(set, sampleOf(kIn), 3, t, ControlAction::Record);
    TEST_ASSERT_TRUE(set.reading(ControlAction::Record, r));
    TEST_ASSERT_TRUE_MESSAGE(r.baselined, "a qualified sample left the control unbaselined");
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(an_assigned_trigger_presses_its_own_action_only);
    RUN_TEST(an_unassigned_control_never_emits);
    RUN_TEST(a_record_switch_enters_and_leaves);
    RUN_TEST(a_mode_selector_names_the_region_entered);
    RUN_TEST(the_selector_orientation_swaps_the_regions);
    RUN_TEST(enabling_a_third_mode_gives_the_selector_a_third_region);
    RUN_TEST(a_kind_its_action_may_not_take_is_held_unassigned);
    RUN_TEST(only_a_changed_control_is_re_baselined);
    RUN_TEST(changing_the_kind_re_baselines);
    RUN_TEST(rebaseline_consumes_a_control_held_in_range);
    RUN_TEST(the_latch_is_readable_per_action);
    RUN_TEST(the_reading_comes_from_the_evaluator_not_the_document);
    RUN_TEST(a_control_reads_as_not_yet_baselined_until_it_qualifies);
    return UNITY_END();
}
