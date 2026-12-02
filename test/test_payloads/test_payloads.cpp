// The payload layouts the control poll and FC identification read, at byte
// level.

#include <unity.h>

#include <string.h>

#include "MspPayloads.h"

void setUp() {}
void tearDown() {}

namespace
{

// bf/src/main/fc/runtime_config.h at 2025.12.5, as it appears on the wire.
const uint32_t kWireBfRxFailsafe = 0x00000004;

struct Writer
{
    uint8_t p[64];
    uint8_t n;

    Writer()
        : n(0) { memset(p, 0, sizeof(p)); }

    void u8(uint8_t v) { p[n++] = v; }
    void u16(uint16_t v)
    {
        u8((uint8_t)v);
        u8((uint8_t)(v >> 8));
    }
    void u32(uint32_t v)
    {
        u16((uint16_t)v);
        u16((uint16_t)(v >> 16));
    }
};

// Writes exactly what bf/src/main/msp/msp.c:1099-1141 writes, in that order,
// so a layout change upstream shows up here as a failing test rather than as a
// misread flag word.
void buildBfStatus(Writer &w, uint32_t flightModeFlags,
                   const uint8_t *extraFlags, uint8_t extraCount,
                   uint32_t armingDisableFlags)
{
    w.u16(125);             // task delta time
    w.u16(0);               // i2c errors
    w.u16(0x0021);          // sensors
    w.u32(flightModeFlags); // low 32 bits, unconditional
    w.u8(0);                // pid profile index
    w.u16(12);              // system load
    w.u16(0);               // gyro cycle time
    w.u8(extraCount);       // <-- everything after this shifts
    for (uint8_t i = 0; i < extraCount; i++)
        w.u8(extraFlags[i]);
    w.u8(29); // ARMING_DISABLE_FLAGS_COUNT
    w.u32(armingDisableFlags);
    w.u8(0);   // config state flags
    w.u16(35); // CPU temp
    w.u8(6);   // rate profile count
}

// inav/src/main/fc/fc_msp.c:465-476 at 8.0.1.
void buildInavStatus(Writer &w, uint32_t armingFlags)
{
    w.u16(500);    // cycle time
    w.u16(0);      // i2c errors
    w.u16(0x0021); // sensor status
    w.u16(18);     // average system load
    w.u8(0);       // battery profile | config profile
    w.u32(armingFlags);
    for (int i = 0; i < 8; i++)
        w.u8(0); // box mode flags
    w.u8(0);     // mixer profile
}

} // namespace

// ---- Betaflight MSP_STATUS -------------------------------------------------

void the_guard_is_read_from_a_status_with_no_extended_flags()
{
    Writer w;
    buildBfStatus(w, 0, nullptr, 0, kWireBfRxFailsafe);

    BfStatus s;
    TEST_ASSERT_TRUE(mspDecodeBfStatus(w.p, w.n, s));
    TEST_ASSERT_TRUE(s.rxFailsafeAsserted());
}

void the_guard_is_read_from_a_status_that_carries_extended_flags()
{
    const uint8_t extra[3] = {0x01, 0x02, 0x03};
    Writer w;
    buildBfStatus(w, 0x00000401, extra, 3, kWireBfRxFailsafe);

    BfStatus s;
    TEST_ASSERT_TRUE(mspDecodeBfStatus(w.p, w.n, s));
    TEST_ASSERT_TRUE(s.rxFailsafeAsserted());
    TEST_ASSERT_EQUAL_UINT32(0x00000401, s.flightModeFlags);
}

void a_fixed_offset_would_read_an_unrelated_word_as_the_guard()
{
    // The extended-flag bytes are chosen so that a decoder indexing where the
    // flags sit when the block is EMPTY finds bit 2 set. The real word is
    // clear, so the two answers disagree and only the walking decoder is right.
    const uint8_t extra[2] = {0x00, 0x04};
    Writer w;
    buildBfStatus(w, 0, extra, 2, 0);

    TEST_ASSERT_EQUAL_UINT8(0x04, w.p[17]); // what the naive read starts at

    BfStatus s;
    TEST_ASSERT_TRUE(mspDecodeBfStatus(w.p, w.n, s));
    TEST_ASSERT_EQUAL_UINT32(0, s.armingDisableFlags);
    TEST_ASSERT_FALSE(s.rxFailsafeAsserted());
}

void the_guard_is_bit_two_and_not_a_neighbouring_arming_reason()
{
    const uint32_t failsafeSystem = 1UL << 1; // ARMING_DISABLED_FAILSAFE
    const uint32_t notDisarmed = 1UL << 3;    // ARMING_DISABLED_NOT_DISARMED
    Writer w;
    buildBfStatus(w, 0, nullptr, 0, failsafeSystem | notDisarmed);

    BfStatus s;
    TEST_ASSERT_TRUE(mspDecodeBfStatus(w.p, w.n, s));
    TEST_ASSERT_FALSE(s.rxFailsafeAsserted());

    // The neighbours alone cannot pin the position: a guard moved anywhere
    // else in the word would also read false here. Asserted against the wire
    // literal so the bit has to be where Betaflight puts it.
    TEST_ASSERT_EQUAL_UINT32(kWireBfRxFailsafe, kBfArmingDisabledRxFailsafe);
}

void a_status_shorter_than_its_own_count_byte_promises_is_refused()
{
    const uint8_t extra[2] = {0, 0};
    Writer w;
    buildBfStatus(w, 0, extra, 2, 0);

    BfStatus s;
    // Cut so the count byte still says 2 but the flag word is not all there.
    TEST_ASSERT_FALSE(mspDecodeBfStatus(w.p, 21, s));
    TEST_ASSERT_TRUE(mspDecodeBfStatus(w.p, 23, s));
}

void a_truncated_status_is_not_a_reading()
{
    Writer w;
    buildBfStatus(w, 0, nullptr, 0, 0);

    BfStatus s;
    TEST_ASSERT_FALSE(mspDecodeBfStatus(w.p, 0, s));
    TEST_ASSERT_FALSE(mspDecodeBfStatus(w.p, 15, s));
}

// ---- INAV MSP2_INAV_STATUS -------------------------------------------------

// The wire values, not the constants under test: asserting a bit position with
// the symbol that defines it agrees with any position it is given.
// inav/src/main/fc/runtime_config.h:22 and :38 at 8.0.1.
const uint32_t kWireArmed = 0x00000004;       // ARMED, bit 2
const uint32_t kWireRcLinkGuard = 0x00040000; // ARMING_DISABLED_RC_LINK, 18

void inav_arming_flags_are_read_at_a_fixed_offset()
{
    Writer w;
    buildInavStatus(w, kWireArmed | kWireRcLinkGuard);

    InavStatus s;
    TEST_ASSERT_TRUE(mspDecodeInavStatus(w.p, w.n, s));
    TEST_ASSERT_TRUE(s.armed());
    TEST_ASSERT_TRUE(s.rcLinkDisabled());
}

void inav_armed_and_rc_link_are_independent_bits()
{
    Writer w;
    buildInavStatus(w, kWireRcLinkGuard);

    InavStatus s;
    TEST_ASSERT_TRUE(mspDecodeInavStatus(w.p, w.n, s));
    TEST_ASSERT_FALSE(s.armed());
    TEST_ASSERT_TRUE(s.rcLinkDisabled());

    Writer w2;
    buildInavStatus(w2, kWireArmed);
    TEST_ASSERT_TRUE(mspDecodeInavStatus(w2.p, w2.n, s));
    TEST_ASSERT_TRUE(s.armed());
    TEST_ASSERT_FALSE(s.rcLinkDisabled());
}

void the_inav_bits_are_not_their_neighbours()
{
    // WAS_EVER_ARMED sits at 3 and SIMULATOR_MODE_HITL at 4; BOXFAILSAFE at 16
    // and THROTTLE at 19 flank the RC-link guard.
    Writer w;
    buildInavStatus(w, 0x00000008 | 0x00000010 | 0x00010000 | 0x00080000);

    InavStatus s;
    TEST_ASSERT_TRUE(mspDecodeInavStatus(w.p, w.n, s));
    TEST_ASSERT_FALSE(s.armed());
    TEST_ASSERT_FALSE(s.rcLinkDisabled());
}

void a_short_inav_status_is_not_a_reading()
{
    Writer w;
    buildInavStatus(w, kInavArmed);

    InavStatus s;
    TEST_ASSERT_FALSE(mspDecodeInavStatus(w.p, 12, s));
    TEST_ASSERT_TRUE(mspDecodeInavStatus(w.p, 13, s));
}

// ---- MSP_RC ----------------------------------------------------------------

void rc_channels_are_little_endian_pairs_counted_by_length()
{
    const uint8_t p[] = {0xDC, 0x05, 0xE8, 0x03, 0xD0, 0x07};

    uint16_t v[18];
    uint8_t n = 0;
    TEST_ASSERT_TRUE(mspDecodeRc(p, sizeof(p), v, 18, n));
    TEST_ASSERT_EQUAL_UINT8(3, n);
    TEST_ASSERT_EQUAL_UINT16(1500, v[0]);
    TEST_ASSERT_EQUAL_UINT16(1000, v[1]);
    TEST_ASSERT_EQUAL_UINT16(2000, v[2]);
}

void an_odd_length_rc_frame_is_refused_rather_than_shifted()
{
    const uint8_t p[] = {0xDC, 0x05, 0xE8};

    uint16_t v[18];
    uint8_t n = 9;
    TEST_ASSERT_FALSE(mspDecodeRc(p, sizeof(p), v, 18, n));
    TEST_ASSERT_EQUAL_UINT8(0, n);
}

void an_empty_rc_frame_is_not_zero_channels()
{
    uint16_t v[18];
    uint8_t n = 9;
    TEST_ASSERT_FALSE(mspDecodeRc(nullptr, 0, v, 18, n));
    TEST_ASSERT_EQUAL_UINT8(0, n);
}

void more_channels_than_the_sample_holds_are_bounded_not_overrun()
{
    uint8_t p[40];
    for (uint8_t i = 0; i < 20; i++)
    {
        p[i * 2] = (uint8_t)(1000 + i);
        p[i * 2 + 1] = (uint8_t)((1000 + i) >> 8);
    }

    uint16_t v[18];
    uint8_t n = 0;
    TEST_ASSERT_TRUE(mspDecodeRc(p, sizeof(p), v, 18, n));
    TEST_ASSERT_EQUAL_UINT8(18, n);
    TEST_ASSERT_EQUAL_UINT16(1017, v[17]);
}

// ---- MSP_FAILSAFE_CONFIG ---------------------------------------------------

void the_failsafe_delay_is_the_first_byte_in_tenths()
{
    const uint8_t p[] = {15, 60, 0xE8, 0x03, 0, 0, 0, 1};

    uint8_t tenths = 0;
    TEST_ASSERT_TRUE(mspDecodeFailsafeDelay(p, sizeof(p), tenths));
    TEST_ASSERT_EQUAL_UINT8(15, tenths);
}

void an_empty_failsafe_config_leaves_condition_b_unavailable()
{
    uint8_t tenths = 7;
    TEST_ASSERT_FALSE(mspDecodeFailsafeDelay(nullptr, 0, tenths));
    TEST_ASSERT_EQUAL_UINT8(7, tenths);
}

// ---- identification's three answers ---------------------------------------

void the_api_major_is_the_second_byte_because_the_protocol_version_leads()
{
    // bf msp.c:633: MSP_PROTOCOL_VERSION, then API major, then API minor.
    const uint8_t p[3] = {0, 1, 47};
    uint8_t major = 0, minor = 0;
    TEST_ASSERT_TRUE(mspDecodeApiVersion(p, 3, major, minor));
    TEST_ASSERT_EQUAL_UINT8(1, major);
    TEST_ASSERT_EQUAL_UINT8(47, minor);

    TEST_ASSERT_FALSE_MESSAGE(mspDecodeApiVersion(p, 2, major, minor),
                              "two bytes were read as an API version");
}

void a_variant_is_exactly_four_characters()
{
    const uint8_t p[4] = {'B', 'T', 'F', 'L'};
    char fourcc[4] = {0, 0, 0, 0};
    TEST_ASSERT_TRUE(mspDecodeFcVariant(p, 4, fourcc));
    TEST_ASSERT_EQUAL_MEMORY("BTFL", fourcc, 4);

    TEST_ASSERT_FALSE_MESSAGE(mspDecodeFcVariant(p, 3, fourcc),
                              "three characters were accepted as a variant identifier");
}

void a_version_is_three_bytes_and_tolerates_betaflights_tail()
{
    // The version is compared as the byte triple, never parsed from the
    // string. Betaflight appends a Pascal string INAV does not send.
    const uint8_t bare[3] = {8, 0, 1};
    uint8_t major = 0, minor = 0, patch = 0;
    TEST_ASSERT_TRUE(mspDecodeFcVersion(bare, 3, major, minor, patch));
    TEST_ASSERT_EQUAL_UINT8(8, major);
    TEST_ASSERT_EQUAL_UINT8(0, minor);
    TEST_ASSERT_EQUAL_UINT8(1, patch);

    const uint8_t tailed[9] = {25, 12, 5, 5, '4', '.', '6', '.', '0'};
    TEST_ASSERT_TRUE(mspDecodeFcVersion(tailed, 9, major, minor, patch));
    TEST_ASSERT_EQUAL_UINT8(25, major);
    TEST_ASSERT_EQUAL_UINT8(12, minor);
    TEST_ASSERT_EQUAL_UINT8(5, patch);

    TEST_ASSERT_FALSE_MESSAGE(mspDecodeFcVersion(tailed, 2, major, minor, patch),
                              "a two-byte version payload was accepted as an answer");
}

// ---- MSP_BOXIDS and the ARM position ----------------------------------------

void the_arm_bit_is_the_position_of_permanent_id_zero()
{
    const uint8_t p[4] = {3, 27, 0, 5};
    uint8_t bit = 255;
    TEST_ASSERT_TRUE(mspDecodeBoxIdsArmBit(p, 4, bit));
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(2, bit, "ARM's position is where permanent ID 0 sits, not 0");

    // The pinned capture's shape: ARM leads, as it does wherever it is active.
    const uint8_t captured[5] = {0, 1, 2, 5, 6};
    TEST_ASSERT_TRUE(mspDecodeBoxIdsArmBit(captured, 5, bit));
    TEST_ASSERT_EQUAL_UINT8(0, bit);
}

void an_arm_box_that_is_not_active_is_no_position()
{
    const uint8_t p[3] = {1, 2, 5};
    uint8_t bit = 0;
    TEST_ASSERT_FALSE_MESSAGE(mspDecodeBoxIdsArmBit(p, 3, bit),
                              "an absent ARM box was given a position");
    TEST_ASSERT_FALSE(mspDecodeBoxIdsArmBit(p, 0, bit));
}

void a_flight_mode_bit_beyond_the_word_is_declined()
{
    BfStatus s;
    s.flightModeFlags = 0xFFFFFFFFUL;
    bool set = false;
    TEST_ASSERT_TRUE(s.flightMode(31, set));
    TEST_ASSERT_TRUE(set);
    TEST_ASSERT_FALSE_MESSAGE(s.flightMode(32, set),
                              "a bit beyond the 32 MSP_STATUS carries at offset 6 was read");

    s.flightModeFlags = 1UL << 4;
    TEST_ASSERT_TRUE(s.flightMode(4, set));
    TEST_ASSERT_TRUE(set);
    TEST_ASSERT_TRUE(s.flightMode(3, set));
    TEST_ASSERT_FALSE(set);
}

// ---- the Betaflight and INAV OSD writes' bytes ------------------------------

void a_betaflight_message_is_subtype_length_and_the_characters()
{
    uint8_t out[32];
    memset(out, 0xAA, sizeof out);
    const uint8_t n = mspEncodeBfCustomMessage(1, "FRNT REC 01:23", out, sizeof out);

    TEST_ASSERT_EQUAL_UINT8(2 + 14, n);
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(8, out[0], "custom message 2 is MSP2TEXT_CUSTOM_MSG_0 + 1 = 8");
    TEST_ASSERT_EQUAL_UINT8(14, out[1]);
    TEST_ASSERT_EQUAL_MEMORY("FRNT REC 01:23", out + 2, 14);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xAA, out[16], "the message was padded past its length");

    // Slot 0 is subtype 7. A blank message is one space and never a length of
    // zero, which Betaflight draws as its CUSTOM_MSGn placeholder.
    TEST_ASSERT_EQUAL_UINT8(3, mspEncodeBfCustomMessage(0, "", out, sizeof out));
    TEST_ASSERT_EQUAL_UINT8(7, out[0]);
    TEST_ASSERT_EQUAL_UINT8(1, out[1]);
    TEST_ASSERT_EQUAL_UINT8(' ', out[2]);
    TEST_ASSERT_EQUAL_UINT8(10, (uint8_t)(mspEncodeBfCustomMessage(3, "X", out, sizeof out), out[0]));
}

void a_betaflight_message_outside_its_slots_or_length_is_not_encoded()
{
    uint8_t out[32];
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(0, mspEncodeBfCustomMessage(4, "X", out, sizeof out),
                                    "Betaflight has four custom messages");
    TEST_ASSERT_EQUAL_UINT8(2 + 16, mspEncodeBfCustomMessage(0, "0123456789ABCDEF", out, sizeof out));
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(0, mspEncodeBfCustomMessage(0, "0123456789ABCDEFG", out, sizeof out),
                                    "a seventeenth character was sent rather than refused");
    TEST_ASSERT_EQUAL_UINT8(0, mspEncodeBfCustomMessage(0, "FRNT", out, 5));
}

void an_inav_element_is_exactly_twenty_eight_bytes_with_the_text_padded()
{
    uint8_t out[32];
    memset(out, 0xAA, sizeof out);
    const uint8_t n = mspEncodeInavCustomElement(1, "CAM1 REC 01:23", out, sizeof out);

    TEST_ASSERT_EQUAL_UINT8_MESSAGE(28, n, "the handler enforces dataSize == 28");
    TEST_ASSERT_EQUAL_UINT8(1, out[0]);                    // element index
    TEST_ASSERT_EQUAL_UINT8(kInavElementTypeText, out[1]); // part0.type
    TEST_ASSERT_EQUAL_UINT8(0, out[2]);                    // part0.value
    TEST_ASSERT_EQUAL_UINT8(0, out[3]);
    TEST_ASSERT_EQUAL_UINT8(kInavElementTypeNone, out[4]); // part1
    TEST_ASSERT_EQUAL_UINT8(0, out[5]);
    TEST_ASSERT_EQUAL_UINT8(0, out[6]);
    TEST_ASSERT_EQUAL_UINT8(kInavElementTypeNone, out[7]); // part2
    TEST_ASSERT_EQUAL_UINT8(0, out[8]);
    TEST_ASSERT_EQUAL_UINT8(0, out[9]);
    TEST_ASSERT_EQUAL_UINT8(kInavVisibilityAlways, out[10]); // visibility
    TEST_ASSERT_EQUAL_UINT8(0, out[11]);
    TEST_ASSERT_EQUAL_UINT8(0, out[12]);
    TEST_ASSERT_EQUAL_MEMORY("CAM1 REC 01:23 ", out + 13, 15);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xAA, out[28], "the element ran past 28 bytes");

    // Blank is fifteen spaces, still 28 bytes: the FC appends the NUL.
    TEST_ASSERT_EQUAL_UINT8(28, mspEncodeInavCustomElement(0, "", out, sizeof out));
    TEST_ASSERT_EQUAL_MEMORY("               ", out + 13, 15);
}

void an_inav_element_outside_its_indices_or_length_is_not_encoded()
{
    uint8_t out[32];
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(0, mspEncodeInavCustomElement(8, "X", out, sizeof out),
                                    "INAV has eight custom elements");
    TEST_ASSERT_EQUAL_UINT8(28, mspEncodeInavCustomElement(7, "0123456789ABCDE", out, sizeof out));
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(0, mspEncodeInavCustomElement(0, "0123456789ABCDEF", out, sizeof out),
                                    "a sixteenth character was sent rather than refused");
    TEST_ASSERT_EQUAL_UINT8(0, mspEncodeInavCustomElement(0, "X", out, 27));
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(the_guard_is_read_from_a_status_with_no_extended_flags);
    RUN_TEST(the_guard_is_read_from_a_status_that_carries_extended_flags);
    RUN_TEST(a_fixed_offset_would_read_an_unrelated_word_as_the_guard);
    RUN_TEST(the_guard_is_bit_two_and_not_a_neighbouring_arming_reason);
    RUN_TEST(a_status_shorter_than_its_own_count_byte_promises_is_refused);
    RUN_TEST(a_truncated_status_is_not_a_reading);
    RUN_TEST(inav_arming_flags_are_read_at_a_fixed_offset);
    RUN_TEST(inav_armed_and_rc_link_are_independent_bits);
    RUN_TEST(the_inav_bits_are_not_their_neighbours);
    RUN_TEST(a_short_inav_status_is_not_a_reading);
    RUN_TEST(rc_channels_are_little_endian_pairs_counted_by_length);
    RUN_TEST(an_odd_length_rc_frame_is_refused_rather_than_shifted);
    RUN_TEST(an_empty_rc_frame_is_not_zero_channels);
    RUN_TEST(more_channels_than_the_sample_holds_are_bounded_not_overrun);
    RUN_TEST(the_failsafe_delay_is_the_first_byte_in_tenths);
    RUN_TEST(an_empty_failsafe_config_leaves_condition_b_unavailable);
    RUN_TEST(the_api_major_is_the_second_byte_because_the_protocol_version_leads);
    RUN_TEST(a_variant_is_exactly_four_characters);
    RUN_TEST(a_version_is_three_bytes_and_tolerates_betaflights_tail);
    RUN_TEST(the_arm_bit_is_the_position_of_permanent_id_zero);
    RUN_TEST(an_arm_box_that_is_not_active_is_no_position);
    RUN_TEST(a_flight_mode_bit_beyond_the_word_is_declined);
    RUN_TEST(a_betaflight_message_is_subtype_length_and_the_characters);
    RUN_TEST(a_betaflight_message_outside_its_slots_or_length_is_not_encoded);
    RUN_TEST(an_inav_element_is_exactly_twenty_eight_bytes_with_the_text_padded);
    RUN_TEST(an_inav_element_outside_its_indices_or_length_is_not_encoded);
    return UNITY_END();
}
