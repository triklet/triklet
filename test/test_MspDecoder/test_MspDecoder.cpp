// The MSP decoder against bytes it did not build: replies captured from real
// flight controllers, and streams that are damaged or interleaved.

#include <unity.h>

#include <string.h>

#include "MspCodec.h"
#include "msp_ids.h"

void setUp() {}
void tearDown() {}

namespace
{

// Betaflight 2025.12.5 answering MSP_FC_VARIANT, as read off its UART.
const uint8_t kBfVariant[] = {0x24, 0x58, 0x3E, 0x00, 0x02, 0x00, 0x04, 0x00,
                              0x42, 0x54, 0x46, 0x4C, 0x15};

// INAV 8.0.0 answering MSP2_INAV_CUSTOM_OSD_ELEMENTS.
const uint8_t kInavElements[] = {0x24, 0x58, 0x3E, 0x00, 0x00, 0x21, 0x03, 0x00,
                                 0x08, 0x0F, 0x03, 0x4A};

// Betaflight 2025.12.5 refusing MSP2_INAV_STATUS.
const uint8_t kBfRefusal[] = {0x24, 0x58, 0x21, 0x00, 0x00, 0x20, 0x00, 0x00, 0x32};

// How many frames the bytes completed.
int frames(MspDecoder &d, const uint8_t *bytes, uint16_t n)
{
    int count = 0;
    for (uint16_t i = 0; i < n; i++)
        count += d.feed(bytes[i]) ? 1 : 0;
    return count;
}

// A reply with every payload byte the same, so no '$' hides inside it.
uint16_t buildFilledReply(uint16_t cmd, uint8_t fill, uint16_t len, uint8_t *out)
{
    uint16_t n = 0;
    out[n++] = '$';
    out[n++] = 'X';
    out[n++] = '>';
    out[n++] = 0;
    out[n++] = (uint8_t)(cmd & 0xFF);
    out[n++] = (uint8_t)(cmd >> 8);
    out[n++] = (uint8_t)(len & 0xFF);
    out[n++] = (uint8_t)(len >> 8);
    memset(out + n, fill, len);
    n = (uint16_t)(n + len);
    out[n] = mspCrc8DvbS2Update(0, out + 3, (uint16_t)(n - 3));
    return (uint16_t)(n + 1);
}

} // namespace

// ---- captured frames -------------------------------------------------------

static void a_betaflight_reply_captured_off_the_wire_decodes()
{
    MspDecoder d;
    TEST_ASSERT_EQUAL(1, frames(d, kBfVariant, sizeof(kBfVariant)));

    TEST_ASSERT_EQUAL_HEX16(MSP_FC_VARIANT, d.cmd());
    TEST_ASSERT_EQUAL(4, d.length());
    TEST_ASSERT_EQUAL_MEMORY("BTFL", d.payload(), 4);
    TEST_ASSERT_FALSE(d.errorReply());
    TEST_ASSERT_EQUAL_UINT32(0, d.discarded());

    // The checksum the flight controller sent, not one this code produced.
    TEST_ASSERT_EQUAL_HEX8(0x15, mspCrc8DvbS2Update(0, kBfVariant + 3, (uint16_t)(sizeof(kBfVariant) - 4)));
}

static void an_inav_reply_with_a_sixteen_bit_id_captured_off_the_wire_decodes()
{
    MspDecoder d;
    TEST_ASSERT_EQUAL(1, frames(d, kInavElements, sizeof(kInavElements)));

    TEST_ASSERT_EQUAL_HEX16(MSP2_INAV_CUSTOM_OSD_ELEMENTS, d.cmd());
    TEST_ASSERT_EQUAL(3, d.length());
    const uint8_t expected[3] = {8, 15, 3};
    TEST_ASSERT_EQUAL_MEMORY(expected, d.payload(), 3);
    TEST_ASSERT_EQUAL_UINT32(0, d.discarded());
}

static void a_refusal_captured_off_the_wire_decodes_as_an_error_reply()
{
    MspDecoder d;
    TEST_ASSERT_EQUAL(1, frames(d, kBfRefusal, sizeof(kBfRefusal)));

    TEST_ASSERT_EQUAL_HEX16(MSP2_INAV_STATUS, d.cmd());
    TEST_ASSERT_EQUAL(0, d.length());
    TEST_ASSERT_TRUE(d.errorReply());
}

// ---- resynchronising -------------------------------------------------------

static void a_dollar_where_the_direction_belongs_opens_the_next_frame()
{
    // "$X" cut short by the frame that follows it.
    MspDecoder d;
    d.feed('$');
    d.feed('X');
    TEST_ASSERT_EQUAL_MESSAGE(1, frames(d, kBfVariant, sizeof(kBfVariant)),
                              "a '$' after \"$X\" was consumed and its frame lost");
    TEST_ASSERT_EQUAL_HEX16(MSP_FC_VARIANT, d.cmd());

    // The abandoned header and the byte that ended it.
    TEST_ASSERT_EQUAL_UINT32(3, d.discarded());
}

static void a_doubled_dollar_after_a_cut_header_still_opens_the_frame()
{
    MspDecoder d;
    d.feed('$');
    d.feed('X');
    d.feed('$');
    TEST_ASSERT_EQUAL_MESSAGE(1, frames(d, kBfVariant, sizeof(kBfVariant)),
                              "\"$X$\" before a frame swallowed it");
    TEST_ASSERT_EQUAL_HEX16(MSP_FC_VARIANT, d.cmd());
    TEST_ASSERT_EQUAL_UINT32(5, d.discarded());
}

static void a_good_frame_after_a_bad_checksum_decodes()
{
    uint8_t bad[sizeof(kBfVariant)];
    memcpy(bad, kBfVariant, sizeof(bad));
    bad[sizeof(bad) - 1] ^= 0xFF;

    MspDecoder d;
    TEST_ASSERT_EQUAL_MESSAGE(0, frames(d, bad, sizeof(bad)), "a frame with a bad checksum was accepted");
    TEST_ASSERT_EQUAL_MESSAGE(1, frames(d, kInavElements, sizeof(kInavElements)),
                              "the frame after a bad checksum did not decode");
    TEST_ASSERT_EQUAL_HEX16(MSP2_INAV_CUSTOM_OSD_ELEMENTS, d.cmd());

    // A failed frame counts once, at its checksum.
    TEST_ASSERT_EQUAL_UINT32(1, d.discarded());
}

// ---- the size bound --------------------------------------------------------

static void a_size_the_buffer_cannot_hold_is_refused_at_the_header()
{
    // A header declaring 65535 bytes: waited out, it would cover every reply
    // for minutes.
    const uint8_t header[] = {'$', 'X', '>', 0x00, 0x01, 0x00, 0xFF, 0xFF};

    MspDecoder d;
    TEST_ASSERT_EQUAL(0, frames(d, header, sizeof(header)));
    TEST_ASSERT_TRUE_MESSAGE(d.idle(), "the decoder stayed inside a frame it cannot hold");
    TEST_ASSERT_EQUAL_UINT32(8, d.discarded());

    TEST_ASSERT_EQUAL_MESSAGE(1, frames(d, kInavElements, sizeof(kInavElements)),
                              "the frame after a refused size did not decode");
    TEST_ASSERT_EQUAL_HEX16(MSP2_INAV_CUSTOM_OSD_ELEMENTS, d.cmd());
    TEST_ASSERT_EQUAL_UINT32(8, d.discarded());
}

static void a_reply_one_byte_too_long_is_noise_and_the_next_frame_decodes()
{
    uint8_t frame[kMspMaxPayload + 1 + 9];
    const uint16_t n = buildFilledReply(MSP_MODE_RANGES, 0x55, kMspMaxPayload + 1, frame);

    MspDecoder d;
    TEST_ASSERT_EQUAL_MESSAGE(0, frames(d, frame, n), "a reply longer than the buffer was accepted");

    // The header, then every payload byte and the checksum as stray bytes.
    TEST_ASSERT_EQUAL_UINT32(8 + kMspMaxPayload + 1 + 1, d.discarded());

    TEST_ASSERT_EQUAL_MESSAGE(1, frames(d, kBfVariant, sizeof(kBfVariant)),
                              "the decoder lost sync after an over-long reply");
    TEST_ASSERT_EQUAL_HEX16(MSP_FC_VARIANT, d.cmd());
}

static void a_reply_that_exactly_fills_the_buffer_decodes_whole()
{
    uint8_t frame[kMspMaxPayload + 9];
    const uint16_t n = buildFilledReply(MSP_MODE_RANGES, 0x55, kMspMaxPayload, frame);

    MspDecoder d;
    TEST_ASSERT_EQUAL(1, frames(d, frame, n));
    TEST_ASSERT_EQUAL(kMspMaxPayload, d.length());
    TEST_ASSERT_EQUAL_HEX8(0x55, d.payload()[kMspMaxPayload - 1]);
    TEST_ASSERT_EQUAL_UINT32(0, d.discarded());
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(a_betaflight_reply_captured_off_the_wire_decodes);
    RUN_TEST(an_inav_reply_with_a_sixteen_bit_id_captured_off_the_wire_decodes);
    RUN_TEST(a_refusal_captured_off_the_wire_decodes_as_an_error_reply);
    RUN_TEST(a_dollar_where_the_direction_belongs_opens_the_next_frame);
    RUN_TEST(a_doubled_dollar_after_a_cut_header_still_opens_the_frame);
    RUN_TEST(a_good_frame_after_a_bad_checksum_decodes);
    RUN_TEST(a_size_the_buffer_cannot_hold_is_refused_at_the_header);
    RUN_TEST(a_reply_one_byte_too_long_is_noise_and_the_next_frame_decodes);
    RUN_TEST(a_reply_that_exactly_fills_the_buffer_decodes_whole);
    return UNITY_END();
}
