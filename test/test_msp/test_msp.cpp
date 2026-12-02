// The MSP client at byte level: the quiet bridge (a missing or late reply never
// blocks and failed requests back off), the incomplete bracket treated as a
// failed one, one transaction outstanding with a deadline and a flat backoff,
// and the v2-native framing.

#include <unity.h>

#include <string.h>

#include "MspClient.h"
#include "MspCodec.h"
#include "MspWire.h"
#include "msp_ids.h"

void setUp()
{
    mspWire = MspWire();
}
void tearDown() {}

namespace
{

// The cases below assert on the three fields separately, so the one Reply is
// unpacked here rather than at every site.
MspClient::Outcome take(MspClient &c, uint16_t &cmd, const uint8_t *&p, uint8_t &len)
{
    const MspClient::Reply r = c.take();
    cmd = r.cmd;
    p = r.payload;
    len = r.len;
    return r.outcome;
}

// Builds a reply the way the FC does, so the decoder is tested against the
// producer's rules rather than against the decoder's own idea of them.
uint16_t buildV2Reply(uint16_t cmd, const uint8_t *payload, uint16_t len, uint8_t *out,
                      bool error = false)
{
    uint16_t n = 0;
    out[n++] = '$';
    out[n++] = 'X';
    out[n++] = error ? '!' : '>';
    const uint16_t body = n;
    out[n++] = 0;
    out[n++] = (uint8_t)(cmd & 0xFF);
    out[n++] = (uint8_t)(cmd >> 8);
    out[n++] = (uint8_t)(len & 0xFF);
    out[n++] = (uint8_t)(len >> 8);
    for (uint16_t i = 0; i < len; i++)
        out[n++] = payload[i];
    const uint8_t crc = mspCrc8DvbS2Update(0, out + body, (uint16_t)(n - body));
    out[n++] = crc;
    return n;
}

// A v1 frame, the way an FC that was asked in v1 would answer. Nothing asks in
// v1 any more, so this exists to pin that the decoder treats one as noise.
uint16_t buildV1Reply(uint8_t cmd, const uint8_t *payload, uint8_t len, uint8_t *out)
{
    uint16_t n = 0;
    out[n++] = '$';
    out[n++] = 'M';
    out[n++] = '>';
    const uint16_t body = n;
    out[n++] = len;
    out[n++] = cmd;
    for (uint8_t i = 0; i < len; i++)
        out[n++] = payload[i];
    uint8_t x = 0;
    for (uint16_t i = body; i < n; i++)
        x ^= out[i];
    out[n++] = x;
    return n;
}

} // namespace

// ---- the checksums ---------------------------------------------------------

static void the_v2_crc_is_dvb_s2_over_the_polynomial_betaflight_uses()
{
    // bf/src/main/common/crc.h:33 fixes the polynomial at 0xD5. One known
    // vector pins the bit order, which is the half a reimplementation gets
    // wrong while still producing a plausible-looking byte.
    TEST_ASSERT_EQUAL_HEX8(0x00, mspCrc8DvbS2(0, 0));
    TEST_ASSERT_EQUAL_HEX8(0xD5, mspCrc8DvbS2(0, 0x01));

    const uint8_t d[3] = {0x01, 0x02, 0x03};
    TEST_ASSERT_EQUAL_HEX8(mspCrc8DvbS2(mspCrc8DvbS2(mspCrc8DvbS2(0, 1), 2), 3),
                           mspCrc8DvbS2Update(0, d, 3));
}

// ---- encoding --------------------------------------------------------------

static void a_small_id_goes_out_v2_native_too()
{
    // Ids below 256 keep their v1 meaning under v2-native framing (elrs
    // msp.cpp:14), and both pinned FCs answer every one of them $X>.
    uint8_t out[16];
    const uint8_t n = mspEncodeFrame(MSP_API_VERSION, nullptr, 0, out, sizeof(out));

    TEST_ASSERT_EQUAL(9, n);
    TEST_ASSERT_EQUAL_HEX8('$', out[0]);
    TEST_ASSERT_EQUAL_HEX8('X', out[1]);
    TEST_ASSERT_EQUAL_HEX8('<', out[2]);
    TEST_ASSERT_EQUAL_HEX8(0, out[3]);               // flags
    TEST_ASSERT_EQUAL_HEX8(MSP_API_VERSION, out[4]); // cmd low
    TEST_ASSERT_EQUAL_HEX8(0, out[5]);               // cmd high
    TEST_ASSERT_EQUAL_HEX8(0, out[6]);               // size
    TEST_ASSERT_EQUAL_HEX8(0, out[7]);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(mspCrc8DvbS2Update(0, out + 3, 5), out[8],
                                   "the checksum did not start at the flags byte");
}

static void a_v2_request_carries_the_command_little_endian()
{
    uint8_t out[16];
    const uint8_t n = mspEncodeFrame(MSP2_INAV_STATUS, nullptr, 0, out, sizeof(out));

    TEST_ASSERT_EQUAL(9, n);
    TEST_ASSERT_EQUAL_HEX8('X', out[1]);
    TEST_ASSERT_EQUAL_HEX8(0x00, out[4]); // cmd low
    TEST_ASSERT_EQUAL_HEX8(0x20, out[5]); // cmd high -- 0x2000
    TEST_ASSERT_EQUAL_HEX8(mspCrc8DvbS2Update(0, out + 3, 5), out[8]);
}

static void a_write_carries_its_payload_under_the_same_checksum()
{
    // The two permitted writes (both OSD text) are the only frames with a
    // payload. The size field is the payload's, and the checksum runs from the
    // flags byte over it.
    const uint8_t payload[4] = {7, 2, 'H', 'I'};
    uint8_t out[32];
    const uint8_t n = mspEncodeFrame(MSP2_SET_TEXT, payload, 4, out, sizeof(out));

    TEST_ASSERT_EQUAL(9 + 4, n);
    TEST_ASSERT_EQUAL_HEX8('<', out[2]);
    TEST_ASSERT_EQUAL_HEX8(0x07, out[4]); // 0x3007 low
    TEST_ASSERT_EQUAL_HEX8(0x30, out[5]); // 0x3007 high
    TEST_ASSERT_EQUAL_HEX8(4, out[6]);    // size
    TEST_ASSERT_EQUAL_HEX8(0, out[7]);
    TEST_ASSERT_EQUAL_MEMORY(payload, out + 8, 4);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(mspCrc8DvbS2Update(0, out + 3, 9), out[12],
                                   "the checksum did not cover the payload");

    // A read is the same frame with nothing in it.
    uint8_t read[16];
    TEST_ASSERT_EQUAL(9, mspEncodeFrame(MSP_STATUS, nullptr, 0, read, sizeof(read)));
}

static void a_payload_longer_than_any_permitted_write_is_refused_whole()
{
    uint8_t payload[kMspMaxWritePayload + 1];
    memset(payload, 0x55, sizeof(payload));
    uint8_t out[64];
    TEST_ASSERT_EQUAL(9 + kMspMaxWritePayload,
                      mspEncodeFrame(MSP2_INAV_SET_CUSTOM_OSD_ELEMENTS, payload, kMspMaxWritePayload,
                                     out, sizeof(out)));
    memset(out, 0xAA, sizeof(out));
    TEST_ASSERT_EQUAL_MESSAGE(0, mspEncodeFrame(MSP2_INAV_SET_CUSTOM_OSD_ELEMENTS, payload, kMspMaxWritePayload + 1, out, sizeof(out)),
                              "a payload longer than the longest permitted write was encoded");
    TEST_ASSERT_EQUAL_HEX8(0xAA, out[0]);
}

static void a_frame_that_would_not_fit_is_not_half_written()
{
    uint8_t out[4] = {0xAA, 0xAA, 0xAA, 0xAA};
    TEST_ASSERT_EQUAL_MESSAGE(0, mspEncodeFrame(MSP_RC, nullptr, 0, out, sizeof(out)),
                              "a request was encoded into a buffer too small for it");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xAA, out[0],
                                   "a frame that did not fit still wrote into the buffer");
}

// ---- decoding --------------------------------------------------------------

static void a_reply_completes_only_at_its_checksum()
{
    const uint8_t body[3] = {1, 46, 0};
    uint8_t frame[32];
    const uint16_t n = buildV2Reply(MSP_API_VERSION, body, 3, frame);

    MspDecoder d;
    for (uint16_t i = 0; i + 1 < n; i++)
    {
        TEST_ASSERT_FALSE_MESSAGE(d.feed(frame[i]), "a frame completed before its checksum");
    }
    TEST_ASSERT_TRUE(d.feed(frame[n - 1]));

    TEST_ASSERT_EQUAL(MSP_API_VERSION, d.cmd());
    TEST_ASSERT_EQUAL(3, d.length());
    TEST_ASSERT_EQUAL(46, d.payload()[1]);
    TEST_ASSERT_FALSE(d.errorReply());
}

static void a_v1_frame_is_noise_and_the_stream_stays_in_sync()
{
    // Upstream's parser drops anything that is not $X (elrs msp.cpp:39-49),
    // and so does this one now: a $M> frame is counted as discarded bytes, and
    // the v2 frame after it decodes.
    const uint8_t body[3] = {1, 46, 0};
    uint8_t frame[32];
    const uint16_t n = buildV1Reply(MSP_API_VERSION, body, 3, frame);

    MspDecoder d;
    for (uint16_t i = 0; i < n; i++)
    {
        TEST_ASSERT_FALSE_MESSAGE(d.feed(frame[i]), "a v1 frame was decoded as a reply");
    }
    TEST_ASSERT_TRUE_MESSAGE(d.discarded() >= 2, "a v1 frame was not counted as noise");

    uint8_t next[32];
    const uint16_t m = buildV2Reply(MSP_API_VERSION, body, 3, next);
    bool done = false;
    for (uint16_t i = 0; i < m; i++)
        done = d.feed(next[i]);
    TEST_ASSERT_TRUE_MESSAGE(done, "the decoder lost sync after a v1 frame");
    TEST_ASSERT_EQUAL(MSP_API_VERSION, d.cmd());
}

static void a_v2_reply_decodes_to_its_payload()
{
    const uint8_t body[4] = {0xDE, 0xAD, 0xBE, 0xEF};
    uint8_t frame[32];
    const uint16_t n = buildV2Reply(MSP2_INAV_STATUS, body, 4, frame);

    MspDecoder d;
    bool done = false;
    for (uint16_t i = 0; i < n; i++)
        done = d.feed(frame[i]);

    TEST_ASSERT_TRUE(done);
    TEST_ASSERT_EQUAL_HEX16(MSP2_INAV_STATUS, d.cmd());
    TEST_ASSERT_EQUAL(4, d.length());
    TEST_ASSERT_EQUAL_HEX8(0xEF, d.payload()[3]);
}

static void an_empty_payload_reply_is_a_reply()
{
    uint8_t frame[16];
    const uint16_t n = buildV2Reply(MSP_STATUS, nullptr, 0, frame);

    MspDecoder d;
    bool done = false;
    for (uint16_t i = 0; i < n; i++)
        done = d.feed(frame[i]);

    TEST_ASSERT_TRUE_MESSAGE(done, "a zero-length reply was not recognised as complete");
    TEST_ASSERT_EQUAL(0, d.length());
}

static void an_error_reply_is_distinguished_from_an_answer()
{
    // Telling the post-identification outcomes apart needs the difference: '!'
    // means the command was understood and refused, which is not the same
    // evidence as silence.
    uint8_t frame[16];
    const uint16_t n = buildV2Reply(MSP_BOXIDS, nullptr, 0, frame, true);

    MspDecoder d;
    bool done = false;
    for (uint16_t i = 0; i < n; i++)
        done = d.feed(frame[i]);

    TEST_ASSERT_TRUE(done);
    TEST_ASSERT_TRUE_MESSAGE(d.errorReply(), "an '!' reply was read as an answer");
}

static void a_corrupt_checksum_yields_no_reply()
{
    const uint8_t body[3] = {1, 46, 0};
    uint8_t frame[32];
    const uint16_t n = buildV2Reply(MSP_API_VERSION, body, 3, frame);
    frame[n - 1] ^= 0xFF;

    MspDecoder d;
    for (uint16_t i = 0; i < n; i++)
    {
        TEST_ASSERT_FALSE_MESSAGE(d.feed(frame[i]), "a frame with a bad checksum was accepted");
    }
}

static void noise_before_a_frame_is_counted_and_stepped_over()
{
    const uint8_t body[3] = {1, 46, 0};
    uint8_t frame[32];
    const uint16_t n = buildV2Reply(MSP_API_VERSION, body, 3, frame);

    MspDecoder d;
    // A '$' that is not a header, then a real frame.
    d.feed('$');
    d.feed('z');
    bool done = false;
    for (uint16_t i = 0; i < n; i++)
        done = d.feed(frame[i]);

    TEST_ASSERT_TRUE_MESSAGE(done, "a frame after noise did not decode");
    TEST_ASSERT_TRUE_MESSAGE(d.discarded() >= 2, "noise before a frame was not counted");
}

static void a_dollar_immediately_after_a_false_start_still_opens_a_frame()
{
    // "$$M>..." -- the second '$' is the real header. Restarting at Dollar
    // rather than at Version would eat it and lose the frame.
    const uint8_t body[3] = {1, 46, 0};
    uint8_t frame[32];
    const uint16_t n = buildV2Reply(MSP_API_VERSION, body, 3, frame);

    MspDecoder d;
    d.feed('$');
    bool done = false;
    for (uint16_t i = 0; i < n; i++)
        done = d.feed(frame[i]);

    TEST_ASSERT_TRUE_MESSAGE(done, "a doubled '$' swallowed the frame that followed");
}

// ---- one outstanding, a deadline, a flat backoff ----------------------------

static void only_one_transaction_is_outstanding()
{
    MspClient c(100);

    TEST_ASSERT_TRUE(c.request(MSP_API_VERSION, 0));
    TEST_ASSERT_FALSE_MESSAGE(c.request(MSP_FC_VARIANT, 0),
                              "a second transaction opened while the first was outstanding");
    TEST_ASSERT_EQUAL_MESSAGE(9, mspWire.outLen, "a refused request still reached the wire");
}

static void an_answer_terminates_the_transaction_and_clears_the_backoff()
{
    MspClient c(100);
    TEST_ASSERT_TRUE(c.request(MSP_API_VERSION, 0));

    const uint8_t body[3] = {1, 46, 0};
    uint8_t frame[32];
    mspWire.push(frame, buildV2Reply(MSP_API_VERSION, body, 3, frame));
    c.update(10);

    uint16_t cmd = 0;
    const uint8_t *p = nullptr;
    uint8_t len = 0;
    TEST_ASSERT_EQUAL((int)MspClient::Outcome::Answered, (int)take(c, cmd, p, len));
    TEST_ASSERT_EQUAL(MSP_API_VERSION, cmd);
    TEST_ASSERT_EQUAL(3, len);
    TEST_ASSERT_EQUAL(46, p[1]);

    TEST_ASSERT_FALSE(c.outstanding());
    TEST_ASSERT_EQUAL_MESSAGE(0, c.msUntilMayRequest(10),
                              "a successful transaction imposed a retry backoff");
}

static void take_reports_once_and_then_nothing()
{
    MspClient c(100);
    c.request(MSP_API_VERSION, 0);

    const uint8_t body[3] = {1, 46, 0};
    uint8_t frame[32];
    mspWire.push(frame, buildV2Reply(MSP_API_VERSION, body, 3, frame));
    c.update(10);

    uint16_t cmd = 0;
    const uint8_t *p = nullptr;
    uint8_t len = 0;
    TEST_ASSERT_EQUAL((int)MspClient::Outcome::Answered, (int)take(c, cmd, p, len));
    TEST_ASSERT_EQUAL_MESSAGE((int)MspClient::Outcome::None, (int)take(c, cmd, p, len),
                              "a terminal outcome was delivered twice");
}

static void a_silent_fc_times_out_at_the_deadline_and_backs_off_one_second()
{
    MspClient c(100);
    c.request(MSP_RC, 0);

    c.update(99);
    TEST_ASSERT_TRUE_MESSAGE(c.outstanding(), "the deadline fired early");

    c.update(100);
    uint16_t cmd = 0;
    const uint8_t *p = nullptr;
    uint8_t len = 0;
    TEST_ASSERT_EQUAL((int)MspClient::Outcome::TimedOut, (int)take(c, cmd, p, len));
    TEST_ASSERT_EQUAL_MESSAGE(MSP_RC, cmd, "the timeout did not name the command");

    // The flat 1.0 s post-terminal backoff, measured from termination.
    TEST_ASSERT_FALSE(c.request(MSP_RC, 1099));
    TEST_ASSERT_TRUE_MESSAGE(c.request(MSP_RC, 1100),
                             "the post-terminal backoff was not exactly 1.0 s");
}

static void a_request_after_a_gap_of_more_than_24_8_days_is_sent()
{
    // Idle for more than half the clock's range since the last transaction
    // ended: a signed difference reads the gap as negative and backs off.
    MspClient c(100);
    c.request(MSP_RC, 0);
    c.update(100);
    c.take();

    const uint32_t later = 100 + 0x80000000u;
    TEST_ASSERT_EQUAL_UINT32(0, c.msUntilMayRequest(later));
    TEST_ASSERT_TRUE(c.request(MSP_RC, later));
}

static void a_timeout_drops_a_part_read_frame()
{
    // A header whose size is in bounds but whose body never comes: without the
    // timeout dropping it, the next reply would be read as its payload.
    MspClient c(100);
    c.request(MSP_RC, 0);
    uint8_t full[kMspMaxPayload] = {};
    uint8_t header[kMspMaxPayload + 9];
    buildV2Reply(MSP_RC, full, kMspMaxPayload, header);
    mspWire.push(header, 8);
    c.update(10);
    TEST_ASSERT_FALSE(c.decoder().idle());

    c.update(100);
    TEST_ASSERT_TRUE_MESSAGE(c.decoder().idle(), "the timeout left the frame open");

    const uint8_t body[3] = {1, 46, 0};
    uint8_t frame[32];
    TEST_ASSERT_TRUE(c.request(MSP_API_VERSION, 1100));
    mspWire.push(frame, buildV2Reply(MSP_API_VERSION, body, 3, frame));
    c.update(1110);

    uint16_t cmd = 0;
    const uint8_t *p = nullptr;
    uint8_t len = 0;
    TEST_ASSERT_EQUAL((int)MspClient::Outcome::Answered, (int)take(c, cmd, p, len));
    TEST_ASSERT_EQUAL(MSP_API_VERSION, cmd);
}

static void a_late_reply_is_not_read_as_the_answer_to_the_next_request()
{
    // This is what the post-terminal backoff buys: the answer to a timed-out
    // request arrives while nothing is outstanding, so it is dropped rather
    // than satisfying whatever was asked for next.
    MspClient c(100);
    c.request(MSP_RC, 0);
    c.update(100);

    uint16_t cmd = 0;
    const uint8_t *p = nullptr;
    uint8_t len = 0;
    TEST_ASSERT_EQUAL((int)MspClient::Outcome::TimedOut, (int)take(c, cmd, p, len));

    const uint8_t stale[4] = {9, 9, 9, 9};
    uint8_t frame[32];
    mspWire.push(frame, buildV2Reply(MSP_RC, stale, 4, frame));
    c.update(200);

    TEST_ASSERT_EQUAL_MESSAGE((int)MspClient::Outcome::None, (int)take(c, cmd, p, len),
                              "a late reply terminated a transaction that was not running");
    TEST_ASSERT_EQUAL_MESSAGE(1, c.unmatched(), "the late reply was not counted");
}

static void a_reply_to_another_command_does_not_satisfy_this_one()
{
    MspClient c(100);
    c.request(MSP_FC_VARIANT, 0);

    uint8_t frame[32];
    mspWire.push(frame, buildV2Reply(MSP_STATUS, nullptr, 0, frame));
    c.update(10);

    uint16_t cmd = 0;
    const uint8_t *p = nullptr;
    uint8_t len = 0;
    TEST_ASSERT_EQUAL_MESSAGE((int)MspClient::Outcome::None, (int)take(c, cmd, p, len),
                              "a reply to a different command terminated this transaction");
    TEST_ASSERT_TRUE_MESSAGE(c.outstanding(), "the transaction was closed by a foreign reply");
}

static void an_error_reply_terminates_without_success()
{
    MspClient c(100);
    c.request(MSP_BOXIDS, 0);

    uint8_t frame[32];
    mspWire.push(frame, buildV2Reply(MSP_BOXIDS, nullptr, 0, frame, true));
    c.update(10);

    uint16_t cmd = 0;
    const uint8_t *p = nullptr;
    uint8_t len = 0;
    TEST_ASSERT_EQUAL((int)MspClient::Outcome::Rejected, (int)take(c, cmd, p, len));
    TEST_ASSERT_EQUAL_MESSAGE(1000, c.msUntilMayRequest(10),
                              "a refusal was treated as a success and skipped the backoff");
}

// The continuity-loss run of consecutive timeouts. Two timeouts are staged,
// then each candidate clearing event is applied to that same state, so every
// case is judged against one starting point rather than four.
static void twoTimeouts(MspClient &c)
{
    uint16_t cmd = 0;
    const uint8_t *p = nullptr;
    uint8_t len = 0;

    c.request(MSP_RC, 0);
    c.update(200);
    take(c, cmd, p, len);
    TEST_ASSERT_EQUAL_UINT8(1, c.consecutiveTimeouts());

    c.request(MSP_RC, 1300);
    c.update(1500);
    take(c, cmd, p, len);
    TEST_ASSERT_EQUAL_UINT8(2, c.consecutiveTimeouts());
}

static void an_answer_clears_the_continuity_run()
{
    MspClient c(100);
    twoTimeouts(c);

    uint8_t frame[32];
    uint16_t cmd = 0;
    const uint8_t *p = nullptr;
    uint8_t len = 0;
    c.request(MSP_RC, 2600);
    mspWire.push(frame, buildV2Reply(MSP_RC, nullptr, 0, frame));
    c.update(2610);
    TEST_ASSERT_EQUAL((int)MspClient::Outcome::Answered, (int)take(c, cmd, p, len));
    TEST_ASSERT_EQUAL_UINT8(0, c.consecutiveTimeouts());
}

static void an_error_reply_clears_the_continuity_run()
{
    // A conforming '!' proves a live FC speaking MSP. Counting it would make a
    // build that refuses one polled command read as an FC rebooting forever.
    MspClient c(100);
    twoTimeouts(c);

    uint8_t frame[32];
    uint16_t cmd = 0;
    const uint8_t *p = nullptr;
    uint8_t len = 0;
    c.request(MSP_RC, 2600);
    mspWire.push(frame, buildV2Reply(MSP_RC, nullptr, 0, frame, true));
    c.update(2610);
    TEST_ASSERT_EQUAL((int)MspClient::Outcome::Rejected, (int)take(c, cmd, p, len));
    TEST_ASSERT_EQUAL_UINT8(0, c.consecutiveTimeouts());
}

static void a_corrupt_frame_does_not_clear_the_continuity_run()
{
    // Nothing about a checksum failure says the FC answered what was asked, so
    // the transaction stays outstanding and goes on to time out.
    MspClient c(100);
    twoTimeouts(c);

    uint8_t frame[32];
    const uint16_t n = buildV2Reply(MSP_RC, nullptr, 0, frame);
    frame[n - 1] ^= 0xFF;

    uint16_t cmd = 0;
    const uint8_t *p = nullptr;
    uint8_t len = 0;
    c.request(MSP_RC, 2600);
    mspWire.push(frame, n);
    c.update(2610);
    TEST_ASSERT_EQUAL((int)MspClient::Outcome::None, (int)take(c, cmd, p, len));
    TEST_ASSERT_EQUAL_UINT8(2, c.consecutiveTimeouts());

    c.update(2800);
    TEST_ASSERT_EQUAL((int)MspClient::Outcome::TimedOut, (int)take(c, cmd, p, len));
    TEST_ASSERT_EQUAL_UINT8(3, c.consecutiveTimeouts());
}

static void a_reply_to_another_command_does_not_clear_the_continuity_run()
{
    MspClient c(100);
    twoTimeouts(c);

    uint8_t frame[32];
    c.request(MSP_RC, 2600);
    mspWire.push(frame, buildV2Reply(MSP_STATUS, nullptr, 0, frame));
    c.update(2610);
    TEST_ASSERT_EQUAL_UINT8(2, c.consecutiveTimeouts());
    TEST_ASSERT_EQUAL_UINT32(1, c.unmatched());
}

static void an_undeliverable_request_neither_advances_nor_clears_the_run()
{
    // Evidence about the bridge, not about the FC, so it is neither.
    MspClient c(100);
    twoTimeouts(c);

    mspWire.refuse = true;
    uint16_t cmd = 0;
    const uint8_t *p = nullptr;
    uint8_t len = 0;
    TEST_ASSERT_FALSE(c.request(MSP_RC, 2600));
    TEST_ASSERT_EQUAL((int)MspClient::Outcome::Unsendable, (int)take(c, cmd, p, len));
    TEST_ASSERT_EQUAL_UINT8(2, c.consecutiveTimeouts());
}

static void a_port_that_will_not_take_the_frame_terminates_the_attempt()
{
    mspWire.refuse = true;
    MspClient c(100);

    TEST_ASSERT_FALSE(c.request(MSP_RC, 0));
    uint16_t cmd = 0;
    const uint8_t *p = nullptr;
    uint8_t len = 0;
    TEST_ASSERT_EQUAL((int)MspClient::Outcome::Unsendable, (int)take(c, cmd, p, len));
    TEST_ASSERT_FALSE_MESSAGE(c.outstanding(),
                              "a frame that never went out left a transaction outstanding");
    TEST_ASSERT_EQUAL_MESSAGE(1000, c.msUntilMayRequest(0),
                              "an unsendable frame did not back off, so it would retry-storm");
}

static void a_held_request_never_reaches_the_wire()
{
    MspClient c(100);
    c.holdRequests(true);

    TEST_ASSERT_FALSE_MESSAGE(c.mayRequest(0), "a held client said it may request now");
    TEST_ASSERT_FALSE_MESSAGE(c.request(MSP_API_VERSION, 0), "a held request was accepted");
    TEST_ASSERT_EQUAL_MESSAGE(0, mspWire.outLen, "a held request reached the wire");

    uint16_t cmd = 0;
    const uint8_t *p = nullptr;
    uint8_t len = 0;
    TEST_ASSERT_EQUAL_MESSAGE((int)MspClient::Outcome::None, (int)take(c, cmd, p, len),
                              "a held request terminated as an attempt");

    c.holdRequests(false);
    TEST_ASSERT_TRUE(c.mayRequest(0));
    TEST_ASSERT_TRUE(c.request(MSP_API_VERSION, 0));
    TEST_ASSERT_EQUAL(9, mspWire.outLen);
}

static void a_hold_still_drains_and_applies_the_deadline()
{
    // The hold stops sending only: an answer already on its way is read, and a
    // request already out still times out.
    MspClient c(100);
    TEST_ASSERT_TRUE(c.request(MSP_API_VERSION, 0));
    c.holdRequests(true);

    const uint8_t body[3] = {1, 46, 0};
    uint8_t frame[32];
    mspWire.push(frame, buildV2Reply(MSP_API_VERSION, body, 3, frame));
    c.update(10);

    uint16_t cmd = 0;
    const uint8_t *p = nullptr;
    uint8_t len = 0;
    TEST_ASSERT_EQUAL_MESSAGE((int)MspClient::Outcome::Answered, (int)take(c, cmd, p, len),
                              "a hold stopped the reply being read");

    c.holdRequests(false);
    TEST_ASSERT_TRUE(c.request(MSP_API_VERSION, 20));
    c.holdRequests(true);
    c.update(200);
    TEST_ASSERT_EQUAL_MESSAGE((int)MspClient::Outcome::TimedOut, (int)take(c, cmd, p, len),
                              "a hold stopped the deadline");
}

static void one_update_drains_a_bounded_number_of_bytes()
{
    // A port being written faster than it is read must not hold the
    // loop. The cap is what makes each pass bounded rather than the FC's rate.
    MspClient c(1000);
    c.request(MSP_API_VERSION, 0);

    for (int i = 0; i < 200; i++)
        mspWire.push((const uint8_t *)"\x00", 1);
    const uint8_t body[3] = {1, 46, 0};
    uint8_t frame[32];
    mspWire.push(frame, buildV2Reply(MSP_API_VERSION, body, 3, frame));

    c.update(1);
    uint16_t cmd = 0;
    const uint8_t *p = nullptr;
    uint8_t len = 0;
    TEST_ASSERT_EQUAL_MESSAGE((int)MspClient::Outcome::None, (int)take(c, cmd, p, len),
                              "one update consumed more than its bounded share of the port");

    for (int i = 0; i < 5; i++)
        c.update(2);
    TEST_ASSERT_EQUAL_MESSAGE((int)MspClient::Outcome::Answered, (int)take(c, cmd, p, len),
                              "the reply behind the noise was never reached");
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(the_v2_crc_is_dvb_s2_over_the_polynomial_betaflight_uses);
    RUN_TEST(a_small_id_goes_out_v2_native_too);
    RUN_TEST(a_v2_request_carries_the_command_little_endian);
    RUN_TEST(a_frame_that_would_not_fit_is_not_half_written);
    RUN_TEST(a_write_carries_its_payload_under_the_same_checksum);
    RUN_TEST(a_payload_longer_than_any_permitted_write_is_refused_whole);
    RUN_TEST(a_reply_completes_only_at_its_checksum);
    RUN_TEST(a_v1_frame_is_noise_and_the_stream_stays_in_sync);
    RUN_TEST(a_v2_reply_decodes_to_its_payload);
    RUN_TEST(an_empty_payload_reply_is_a_reply);
    RUN_TEST(an_error_reply_is_distinguished_from_an_answer);
    RUN_TEST(a_corrupt_checksum_yields_no_reply);
    RUN_TEST(noise_before_a_frame_is_counted_and_stepped_over);
    RUN_TEST(a_dollar_immediately_after_a_false_start_still_opens_a_frame);
    RUN_TEST(only_one_transaction_is_outstanding);
    RUN_TEST(an_answer_terminates_the_transaction_and_clears_the_backoff);
    RUN_TEST(take_reports_once_and_then_nothing);
    RUN_TEST(a_silent_fc_times_out_at_the_deadline_and_backs_off_one_second);
    RUN_TEST(a_timeout_drops_a_part_read_frame);
    RUN_TEST(a_request_after_a_gap_of_more_than_24_8_days_is_sent);
    RUN_TEST(a_late_reply_is_not_read_as_the_answer_to_the_next_request);
    RUN_TEST(a_reply_to_another_command_does_not_satisfy_this_one);
    RUN_TEST(an_error_reply_terminates_without_success);
    RUN_TEST(an_answer_clears_the_continuity_run);
    RUN_TEST(an_error_reply_clears_the_continuity_run);
    RUN_TEST(a_corrupt_frame_does_not_clear_the_continuity_run);
    RUN_TEST(a_reply_to_another_command_does_not_clear_the_continuity_run);
    RUN_TEST(an_undeliverable_request_neither_advances_nor_clears_the_run);
    RUN_TEST(a_port_that_will_not_take_the_frame_terminates_the_attempt);
    RUN_TEST(one_update_drains_a_bounded_number_of_bytes);
    RUN_TEST(a_held_request_never_reaches_the_wire);
    RUN_TEST(a_hold_still_drains_and_applies_the_deadline);
    return UNITY_END();
}
