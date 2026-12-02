// DJI DUML byte layer. The vectors are not invented: every framed command here
// is the exact byte string a host tool put on the owner's Osmo Nano, and every
// payload is lifted from that camera's captured replies, so an encoder or an
// offset that drifts from the wire fails here rather than on a camera.
//
// This is the half of a Nano driver that needs no camera and no bench. The
// model is Expected, not Verified (its protocol is demonstrated, its driver not
// qualified), so the codec may exist while the driver stays unqualified;
// nothing here connects to anything.

#include <string.h>

#include <unity.h>

#include "DumlProtocol.h"

void setUp() {}
void tearDown() {}

namespace
{

// ---- frames this campaign actually transmitted ------------------------------
// The host tools printed each frame before sending it, so these are
// transmit-side ground truth.

static const uint8_t kRecordStart[] = {0x55, 0x0E, 0x04, 0x66, 0x02, 0x01, 0x00,
                                       0x03, 0x40, 0x02, 0x02, 0x01, 0xC4, 0x59};
static const uint8_t kRecordStop[] = {0x55, 0x0E, 0x04, 0x66, 0x02, 0x01, 0x00,
                                      0x04, 0x40, 0x02, 0x02, 0x00, 0x91, 0x78};
// The still, seq 6: a frame the camera acknowledged `00`. It is one byte from
// kRecordStart: cmd id 0x01, not 0x02.
static const uint8_t kShootPhoto[] = {0x55, 0x0E, 0x04, 0x66, 0x02, 0x01, 0x00,
                                      0x06, 0x40, 0x02, 0x01, 0x01, 0xF8, 0x55};
static const uint8_t kToPhoto[] = {0x55, 0x0E, 0x04, 0x66, 0x02, 0x01, 0x00,
                                   0x04, 0x40, 0x02, 0xE1, 0x05, 0xCD, 0xEC};
static const uint8_t kToVideo[] = {0x55, 0x0E, 0x04, 0x66, 0x02, 0x01, 0x00,
                                   0x05, 0x40, 0x02, 0xE1, 0x01, 0xAD, 0xA1};
// The photo sub-mode setter, as nano_burst_setter.log put it on the wire on
// 2026-09-22 and had it acknowledged `00` both times: burst at seq 8 (9 frames
// in 3 s), single at seq 10.
static const uint8_t kSubModeBurst[] = {0x55, 0x15, 0x04, 0xA9, 0x02, 0x01, 0x00, 0x08, 0x40, 0x02,
                                        0xFB, 0x01, 0x05, 0x00, 0xB8, 0x0B, 0x00, 0x00, 0x09,
                                        0xE8, 0x2F};
static const uint8_t kSubModeSingle[] = {0x55, 0x15, 0x04, 0xA9, 0x02, 0x01, 0x00, 0x0A, 0x40, 0x02,
                                         0xFB, 0x01, 0x05, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
                                         0xAA, 0x65};
static const uint8_t kWake[] = {0x55, 0x11, 0x04, 0x92, 0x02, 0x1C, 0x00,
                                0x02, 0x40, 0x53, 0x10, 0x00, 0x00, 0x00,
                                0x00, 0xDF, 0xBA};

// The session frames, from nano_wake_run1.log (opener, PIN at seq 4) and
// nano_record_run1.log (PIN at seq 1): identifier "camera-bridge-bench", token
// "osmo", each behind a u8 length.
static const uint8_t kSessionOpen[] = {0x55, 0x0F, 0x04, 0xA2, 0x02, 0xF0, 0x00,
                                       0x01, 0x40, 0x00, 0x2B, 0x04, 0x00, 0xAC, 0x54};
static const uint8_t kPairingPinSeq1[] = {
    0x55, 0x26, 0x04, 0xD1, 0x02, 0x07, 0x00, 0x01, 0x40, 0x07, 0x45,
    0x13, 0x63, 0x61, 0x6D, 0x65, 0x72, 0x61, 0x2D, 0x62, 0x72, 0x69, 0x64, 0x67, 0x65,
    0x2D, 0x62, 0x65, 0x6E, 0x63, 0x68,
    0x04, 0x6F, 0x73, 0x6D, 0x6F,
    0x9D, 0x57};
static const uint8_t kPairingPinSeq4[] = {
    0x55, 0x26, 0x04, 0xD1, 0x02, 0x07, 0x00, 0x04, 0x40, 0x07, 0x45,
    0x13, 0x63, 0x61, 0x6D, 0x65, 0x72, 0x61, 0x2D, 0x62, 0x72, 0x69, 0x64, 0x67, 0x65,
    0x2D, 0x62, 0x65, 0x6E, 0x63, 0x68,
    0x04, 0x6F, 0x73, 0x6D, 0x6F,
    0x5B, 0x52};
// No capture of the approval ack exists. This vector is the output of the PC
// encoder that produced every captured frame above, so the test checks that
// the two encoders agree on the one frame neither has a capture of.
static const uint8_t kApprovalSeq2[] = {0x55, 0x0E, 0x04, 0x66, 0x02, 0x07, 0x00,
                                        0x02, 0xC0, 0x07, 0x46, 0x00, 0x11, 0x2E};

// ---- captured payloads ------------------------------------------------------
// A capture of three observation windows, Video then Photo then Video, 2256
// parameter frames.

static const uint8_t kParamCamStatusVideo[] = {
    0x02, 0x06, 0x00, 0x00, 0xD8, 0x94, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1D,
    0x00, 0x0A, 0x00, 0x63, 0x61, 0x6D, 0x5F, 0x73, 0x74, 0x61, 0x74, 0x75,
    0x73, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x09, 0x00, 0x00, 0x34, 0x70,
    0x01, 0x01, 0x00, 0x01, 0x00, 0x00};
// The cam_storage member of the same run.
// Its value is 40 bytes; @28 and @36 are the two the owner's screen anchored.
static const uint8_t kParamCamStorage[] = {
    0x02, 0x06, 0x00, 0x00, 0xE1, 0x94, 0x00, 0x00, 0x00, 0x00, 0x00, 0x3D,
    0x00, 0x0B, 0x00, 0x63, 0x61, 0x6D, 0x5F, 0x73, 0x74, 0x6F, 0x72, 0x61,
    0x67, 0x65, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x28, 0x00, 0x11, 0x12,
    0x02, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x01, 0x01, 0xC0,
    0x00, 0x00, 0x00, 0xC0, 0x00, 0x00, 0xD0, 0x9E, 0x00, 0x00, 0x9C, 0x0D,
    0x00, 0x00};

// cam_storage's VALUE alone, from a capture taken while the camera's app
// showed a photo count. The accessor takes a parsed parameter, so the test
// builds one over these bytes rather than needing a frame the capture does not
// hold.
static const uint8_t kCamStorageValueCounted[] = {
    0x11, 0x12, 0x02, 0x00, 0x00, 0x02, 0x5A, 0xED, 0x00, 0x00, 0x3F, 0xED,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x01,
    0x01, 0xC0, 0x00, 0x00, 0x00, 0xC0, 0x00, 0x00, 0xDD, 0x0B, 0x00, 0x00,
    0x9C, 0x0D, 0x00, 0x00};

// That run was DOCKED, which is what makes it the vector for the exclusion
// below: @6/@10 carry the dock's 60762/60735 MiB, and they are zero in every
// undocked capture this campaign holds.
static const uint32_t kDockTotalMib = 60762;
static const uint32_t kDockFreeMib = 60735;

// A 0x02/0x80 payload from the same run: the count is here too, at ~9 Hz.
static const uint8_t kCamStatusCounted[] = {
    0x01, 0x02, 0x80, 0x00, 0x00, 0x01, 0xC0, 0x00, 0x00, 0x00, 0xC0, 0x00,
    0x00, 0xDD, 0x0B, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x70, 0x00, 0x00,
    0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00};

// The same frame from an UNDOCKED VIDEO capture, 2026-09-08. It differs from
// the photo vector above in six bytes and no others, which is what the mode
// diff measured: @4, the two u16 capacity fields, and the mode at @57.
static const uint8_t kCamStatusVideo[] = {
    0x01, 0x02, 0x80, 0x00, 0x01, 0x01, 0xC0, 0x00, 0x00, 0x7A, 0xBF, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x93, 0x0D, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x70, 0x00, 0x00,
    0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00};

// The FIRST cam_status of the photo window: byte 3 has moved, byte 4 has not.
static const uint8_t kParamCamStatusLagging[] = {
    0x02, 0x06, 0x00, 0x00, 0x19, 0x98, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1D,
    0x00, 0x0A, 0x00, 0x63, 0x61, 0x6D, 0x5F, 0x73, 0x74, 0x61, 0x74, 0x75,
    0x73, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x09, 0x00, 0x00, 0x34, 0x70,
    0x00, 0x01, 0x00, 0x01, 0x00, 0x00};
// The second, and every one after it in that window.
static const uint8_t kParamCamStatusPhoto[] = {
    0x02, 0x06, 0x00, 0x00, 0x3B, 0x98, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1D,
    0x00, 0x0A, 0x00, 0x63, 0x61, 0x6D, 0x5F, 0x73, 0x74, 0x61, 0x74, 0x75,
    0x73, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x09, 0x00, 0x00, 0x34, 0x70,
    0x00, 0x05, 0x00, 0x01, 0x00, 0x00};
// 37-character name, the longest of the stream's 40 members.
static const uint8_t kParamLongName[] = {
    0x02, 0x06, 0x00, 0x00, 0x20, 0x95, 0x00, 0x00, 0x00, 0x00, 0x00, 0x4C,
    0x00, 0x25, 0x00, 0x63, 0x61, 0x6D, 0x63, 0x61, 0x70, 0x5F, 0x70, 0x68,
    0x6F, 0x74, 0x6F, 0x5F, 0x74, 0x69, 0x6D, 0x65, 0x5F, 0x6C, 0x69, 0x6D,
    0x69, 0x74, 0x65, 0x64, 0x5F, 0x62, 0x75, 0x72, 0x73, 0x74, 0x5F, 0x70,
    0x61, 0x72, 0x61, 0x6D, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1D, 0x00,
    0x01, 0x1A, 0x00, 0x05, 0x00, 0x00, 0x00, 0x00, 0x01, 0xE8, 0x03, 0x00,
    0x00, 0x05, 0xE8, 0x03, 0x00, 0x00, 0x0A, 0xB8, 0x0B, 0x00, 0x00, 0x0F,
    0xB8, 0x0B, 0x00, 0x00, 0x1E};

// 0x02/0x80, idle. 60 bytes, as all 4499 captured status payloads are.
static const uint8_t kStatusIdle[] = {
    0x01, 0x02, 0x80, 0x00, 0x00, 0x01, 0xC0, 0x00, 0x00, 0x00, 0xC0, 0x00,
    0x00, 0xDD, 0x0B, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x70, 0x00, 0x00,
    0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00};

// 0x0D/0x02, byte 20. The charging run walks this from 74 upward one point at a
// time, which is what anchored it.
static const uint8_t kBattery98[] = {
    0x00, 0x43, 0x11, 0x00, 0x00, 0x13, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0xC2, 0x01, 0x00, 0x62, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x40, 0x04, 0x00, 0x00, 0x00, 0x01, 0x01};
static const uint8_t kBattery74[] = {
    0x00, 0x0D, 0x11, 0x00, 0x00, 0xCD, 0x05, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x9A, 0x01, 0x00, 0x4A, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x40, 0x04, 0x00, 0x00, 0x00, 0x01, 0x01};

// A built frame is the wire bytes exactly: the build succeeded, the length is
// the capture's length, and every byte matches. The length check is what stops
// a short build passing a prefix compare.
static void expectFrame(bool built, const uint8_t *buf, uint16_t n, const uint8_t *want, size_t wantLen)
{
    TEST_ASSERT_TRUE(built);
    TEST_ASSERT_EQUAL_UINT16(wantLen, n);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(want, buf, n);
}

// The file's subject is byte order, so it reads a u32 in exactly one place.
static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

// The captured frame with one byte changed: does the parameter parser still
// accept it? It should not -- both invariants hold on every captured frame.
static bool paramParsesWithByte(size_t at, uint8_t value)
{
    uint8_t bad[sizeof(kParamCamStatusVideo)];
    memcpy(bad, kParamCamStatusVideo, sizeof(bad));
    bad[at] = value;
    DumlParam p;
    return dumlParseParam(bad, sizeof(bad), p);
}

} // namespace

// ---- framing ----------------------------------------------------------------

void the_crcs_agree_with_a_frame_this_campaign_did_not_make()
{
    // The only check that cannot pass by agreeing with our own encoder.
    TEST_ASSERT_TRUE(dumlSelfTest());
}

void record_start_and_stop_are_the_bytes_that_drove_the_camera()
{
    uint8_t buf[32];
    uint16_t n = 0;

    // Build, then check: `n` is written by the build, so it cannot be an
    // argument of the same call that builds.
    bool ok = dumlBuildRecord(true, 3, buf, sizeof(buf), n);
    expectFrame(ok, buf, n, kRecordStart, sizeof(kRecordStart));

    ok = dumlBuildRecord(false, 4, buf, sizeof(buf), n);
    expectFrame(ok, buf, n, kRecordStop, sizeof(kRecordStop));
}

void the_still_is_a_different_command_from_the_record_control()
{
    uint8_t buf[32];
    uint16_t n = 0;

    bool ok = dumlBuildShootPhoto(6, buf, sizeof(buf), n);
    expectFrame(ok, buf, n, kShootPhoto, sizeof(kShootPhoto));

    // The two differ in the command id and nothing else -- same set, same
    // receiver, same request flag, same [01]. Asserted rather than left to the
    // reader, because 0x02/0x02 in Photo is REFUSED (`df`) and a one-byte slip
    // would look like a camera fault instead of a wrong frame.
    uint8_t rec[32];
    uint16_t rn = 0;
    TEST_ASSERT_TRUE(dumlBuildRecord(true, 6, rec, sizeof(rec), rn));
    TEST_ASSERT_EQUAL(rn, n);
    TEST_ASSERT_EQUAL_HEX8(kDumlIdRecord, rec[10]);
    TEST_ASSERT_EQUAL_HEX8(kDumlIdShootPhoto, buf[10]);
    for (uint16_t i = 0; i < rn; i++)
    {
        if (i != 10 && i < rn - 2) // the id, and the CRC16 that follows from it
        {
            TEST_ASSERT_EQUAL_HEX8(rec[i], buf[i]);
        }
    }
}

void mode_and_wake_are_the_bytes_that_drove_the_camera()
{
    uint8_t buf[32];
    uint16_t n = 0;

    bool ok = dumlBuildSetMode(kDumlModePhoto, 4, buf, sizeof(buf), n);
    expectFrame(ok, buf, n, kToPhoto, sizeof(kToPhoto));

    ok = dumlBuildSetMode(kDumlModeVideo, 5, buf, sizeof(buf), n);
    expectFrame(ok, buf, n, kToVideo, sizeof(kToVideo));

    // A different receiver role, and a four-byte payload: the wake would pass a
    // test that only ever built one-byte frames to the camera.
    ok = dumlBuildWake(2, buf, sizeof(buf), n);
    expectFrame(ok, buf, n, kWake, sizeof(kWake));
}

void a_built_frame_parses_back_to_what_built_it()
{
    DumlFrame f;
    TEST_ASSERT_EQUAL(DumlParseResult::ValidFrame, dumlParse(kRecordStart, sizeof(kRecordStart), f));
    TEST_ASSERT_EQUAL_UINT8(kDumlSenderApp, f.sender);
    TEST_ASSERT_EQUAL_UINT8(kDumlRecvCamera, f.receiver);
    TEST_ASSERT_EQUAL_UINT16(3, f.seq); // big-endian on the wire
    TEST_ASSERT_EQUAL_UINT8(kDumlRequest, f.flags);
    TEST_ASSERT_EQUAL_UINT8(0x02, f.cmdSet);
    TEST_ASSERT_EQUAL_UINT8(0x02, f.cmdId);
    TEST_ASSERT_EQUAL_UINT16(1, f.payloadLen);
    TEST_ASSERT_EQUAL_UINT8(0x01, f.payload[0]);
}

void a_corrupt_frame_is_invalid_and_yields_no_payload()
{
    // "Arrived corrupt" and "did not arrive" are different findings, and the
    // return value keeps them apart. But a corrupt frame's contents are not
    // the caller's to act on: the struct is cleared, so a reader that
    // forgets to check the result still finds nothing to consume.
    uint8_t bad[sizeof(kRecordStart)];
    memcpy(bad, kRecordStart, sizeof(bad));
    bad[11] ^= 0xFF;

    DumlFrame f;
    f.payload = bad; // stale from an earlier frame, as a reused struct would be
    TEST_ASSERT_EQUAL(DumlParseResult::InvalidFrame, dumlParse(bad, sizeof(bad), f));
    TEST_ASSERT_NULL(f.payload);
    TEST_ASSERT_EQUAL_UINT16(0, f.payloadLen);
    TEST_ASSERT_EQUAL_UINT8(0, f.cmdSet);

    // A bad header CRC is the same outcome, not a NoFrame: the magic and the
    // length were there.
    memcpy(bad, kRecordStart, sizeof(bad));
    bad[3] ^= 0x01;
    TEST_ASSERT_EQUAL(DumlParseResult::InvalidFrame, dumlParse(bad, sizeof(bad), f));
}

void a_frame_declaring_more_than_arrived_is_no_frame()
{
    DumlFrame f;
    // The declared length stays 14 while only 12 bytes are offered.
    TEST_ASSERT_EQUAL(DumlParseResult::NoFrame, dumlParse(kRecordStart, 12, f));
    TEST_ASSERT_EQUAL(DumlParseResult::NoFrame, dumlParse(kRecordStart, 0, f));
}

void trailing_bytes_after_a_frame_do_not_break_its_crc()
{
    // The CRC-16 covers the DECLARED length. Checking it over whatever the
    // notification happened to carry would report a good frame as corrupt the
    // moment two frames shared a packet.
    uint8_t padded[sizeof(kRecordStart) + 4];
    memcpy(padded, kRecordStart, sizeof(kRecordStart));
    memset(padded + sizeof(kRecordStart), 0xAB, 4);

    DumlFrame f;
    TEST_ASSERT_EQUAL(DumlParseResult::ValidFrame, dumlParse(padded, sizeof(padded), f));
    TEST_ASSERT_EQUAL_UINT16(1, f.payloadLen);
    // And the caller can find where the next frame would start without
    // re-reading the length field the parser just decoded.
    TEST_ASSERT_EQUAL_UINT16(sizeof(kRecordStart), f.frameLen);
}

// The response bit is how a driver keeps a camera-originated request on a
// sent id from closing a command nothing answered. Both named flag values
// take the side the campaign observed them on.
void the_response_bit_separates_answers_from_requests()
{
    TEST_ASSERT_TRUE(dumlIsResponse(kDumlResponse));
    TEST_ASSERT_FALSE(dumlIsResponse(kDumlRequest));
}

// The two vectors are two runs, two days and two dock states apart, so every
// claim below is a cross-check between them rather than a restatement of one.
void the_status_frame_carries_the_mode_and_both_capacities()
{
    uint16_t photos = 0, secs = 0;
    uint8_t mode = 0;

    // PHOTO: the video figure is zeroed and the mode is 0x05. The count itself
    // is anchored against 3037 by the_photo_count_is_anchored_and_appears_in_
    // both_frames, which owns that figure and checks it across both frames.
    TEST_ASSERT_TRUE(dumlCamStatusRemainingVideoSeconds(kCamStatusCounted,
                                                        sizeof(kCamStatusCounted), secs));
    TEST_ASSERT_EQUAL_UINT16_MESSAGE(0, secs, "the unit that does not belong to Photo");
    TEST_ASSERT_TRUE(dumlCamStatusMode(kCamStatusCounted,
                                       sizeof(kCamStatusCounted), mode));
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x05, mode, "Photo, in cam_status's own vocabulary");

    // VIDEO: exactly the other way round.
    TEST_ASSERT_TRUE(dumlCamStatusRemainingPhotos(kCamStatusVideo,
                                                  sizeof(kCamStatusVideo), photos));
    TEST_ASSERT_EQUAL_UINT16_MESSAGE(0, photos, "the unit that does not belong to Video");
    TEST_ASSERT_TRUE(dumlCamStatusRemainingVideoSeconds(kCamStatusVideo,
                                                        sizeof(kCamStatusVideo), secs));
    TEST_ASSERT_EQUAL_UINT16_MESSAGE(3475, secs, "Mimo displayed 58MIN");
    TEST_ASSERT_TRUE(dumlCamStatusMode(kCamStatusVideo, sizeof(kCamStatusVideo), mode));
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x01, mode, "Video");
}

// The guards are PER FIELD, so a frame too short for the mode can still answer
// the timer. Each refuses one byte below what it reads and accepts at it.
void a_status_frame_is_refused_only_by_the_field_it_is_too_short_for()
{
    uint16_t photos = 0, secs = 0;
    uint8_t mode = 0;
    TEST_ASSERT_FALSE(dumlCamStatusRemainingPhotos(kCamStatusVideo, 14, photos));
    TEST_ASSERT_TRUE(dumlCamStatusRemainingPhotos(kCamStatusVideo, 15, photos));
    TEST_ASSERT_FALSE(dumlCamStatusRemainingVideoSeconds(kCamStatusVideo, 18, secs));
    TEST_ASSERT_TRUE(dumlCamStatusRemainingVideoSeconds(kCamStatusVideo, 19, secs));
    TEST_ASSERT_FALSE(dumlCamStatusMode(kCamStatusVideo, 57, mode));
    TEST_ASSERT_TRUE(dumlCamStatusMode(kCamStatusVideo, 58, mode));
}

// @9 is the camera's own free space, and the photo vector agrees with the
// cam_storage frame of its OWN run at 49152 -- two frames, one figure. Nothing
// reads it: CameraTelemetry carries minutes and a count, and reporting free
// space as either would be inventing a unit.
void the_status_frame_free_space_agrees_with_cam_storage()
{
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(49152, le32(kCamStatusCounted + 9),
                                     "cam_storage's cameraFreeMib, same run");
}

void an_unsent_mode_code_is_refused()
{
    // SlowMo, TimeLapse and SuperNight are real codes this campaign has never
    // put on a camera. The GoPro driver dead-ended in a mode it could not leave
    // by enabling one it could not drive; the refusal is the cheap half of not
    // repeating that.
    uint8_t buf[32];
    uint16_t n = 0;
    TEST_ASSERT_FALSE(dumlBuildSetMode(0x00, 1, buf, sizeof(buf), n)); // SlowMo
    TEST_ASSERT_FALSE(dumlBuildSetMode(0x02, 1, buf, sizeof(buf), n)); // TimeLapse
    TEST_ASSERT_FALSE(dumlBuildSetMode(0x28, 1, buf, sizeof(buf), n)); // SuperNight
}

void a_frame_that_would_not_fit_is_refused_without_writing()
{
    uint8_t buf[8];
    uint16_t n = 0xFFFF;
    memset(buf, 0x5A, sizeof(buf));
    TEST_ASSERT_FALSE(dumlBuildRecord(true, 1, buf, sizeof(buf), n));
    TEST_ASSERT_FALSE(dumlBuildShootPhoto(1, buf, sizeof(buf), n));
    TEST_ASSERT_EACH_EQUAL_UINT8(0x5A, buf, sizeof(buf));
}

// ---- opening a session --------------------------------------------------------

void the_session_frames_are_the_bytes_that_opened_every_session()
{
    uint8_t buf[64];
    uint16_t n = 0;

    bool ok = dumlBuildSessionOpen(1, buf, sizeof(buf), n);
    expectFrame(ok, buf, n, kSessionOpen, sizeof(kSessionOpen));

    // The same PIN at two sequence numbers, from two different runs: the
    // strings and their length prefixes are the part a literal would get wrong.
    ok = dumlBuildSetPairingPin("camera-bridge-bench", "osmo", 1, buf, sizeof(buf), n);
    expectFrame(ok, buf, n, kPairingPinSeq1, sizeof(kPairingPinSeq1));
    ok = dumlBuildSetPairingPin("camera-bridge-bench", "osmo", 4, buf, sizeof(buf), n);
    expectFrame(ok, buf, n, kPairingPinSeq4, sizeof(kPairingPinSeq4));

    ok = dumlBuildPairingApproval(2, buf, sizeof(buf), n);
    expectFrame(ok, buf, n, kApprovalSeq2, sizeof(kApprovalSeq2));
}

void a_pairing_pin_that_does_not_fit_is_refused_without_writing()
{
    uint8_t buf[64];
    uint16_t n = 0xFFFF;
    memset(buf, 0x5A, sizeof(buf));

    // Two u8 lengths inside a u8 payload length: 2 + a + b must stay <= 255.
    char longId[240];
    memset(longId, 'x', sizeof(longId) - 1);
    longId[sizeof(longId) - 1] = '\0';
    TEST_ASSERT_FALSE(dumlBuildSetPairingPin(longId, "0123456789abcdef", 1, buf, sizeof(buf), n));
    TEST_ASSERT_EACH_EQUAL_UINT8(0x5A, buf, sizeof(buf));

    // And a buffer one byte short of the 38-byte frame.
    TEST_ASSERT_FALSE(dumlBuildSetPairingPin("camera-bridge-bench", "osmo", 1, buf, 37, n));
    TEST_ASSERT_EACH_EQUAL_UINT8(0x5A, buf, sizeof(buf));
    TEST_ASSERT_EQUAL_UINT16(0xFFFF, n);
}

void the_pairing_status_claims_only_the_two_codes_seen()
{
    // 00 01 is the answer every registered run received; 00 02 is what run B
    // got before the owner approved on the camera. A third code is a finding.
    const uint8_t already[] = {0x00, 0x01};
    const uint8_t approval[] = {0x00, 0x02};
    const uint8_t other[] = {0x00, 0x03};
    const uint8_t wrongHi[] = {0x01, 0x01};

    DumlPairingStatus s = DumlPairingStatus::ApprovalRequired;
    TEST_ASSERT_TRUE(dumlPairingStatus(already, sizeof(already), s));
    TEST_ASSERT_EQUAL(DumlPairingStatus::AlreadyPaired, s);
    TEST_ASSERT_TRUE(dumlPairingStatus(approval, sizeof(approval), s));
    TEST_ASSERT_EQUAL(DumlPairingStatus::ApprovalRequired, s);

    TEST_ASSERT_FALSE(dumlPairingStatus(other, sizeof(other), s));
    TEST_ASSERT_FALSE(dumlPairingStatus(wrongHi, sizeof(wrongHi), s));
    TEST_ASSERT_FALSE(dumlPairingStatus(already, 1, s));
    TEST_ASSERT_FALSE(dumlPairingStatus(nullptr, 2, s));
}

// ---- the parameter push -----------------------------------------------------

void the_parameter_frame_layout_holds_on_captured_frames()
{
    DumlParam p;

    TEST_ASSERT_TRUE(dumlParseParam(kParamCamStatusVideo, sizeof(kParamCamStatusVideo), p));
    TEST_ASSERT_TRUE(dumlParamNameIs(p, "cam_status"));
    TEST_ASSERT_EQUAL_UINT16(10, p.nameLen);
    TEST_ASSERT_EQUAL_UINT16(9, p.valueLen);

    // A 37-character name and a 26-byte value: the offsets after the name are
    // where a fixed-size assumption would show up.
    TEST_ASSERT_TRUE(dumlParseParam(kParamLongName, sizeof(kParamLongName), p));
    TEST_ASSERT_TRUE(dumlParamNameIs(p, "camcap_photo_time_limited_burst_param"));
    TEST_ASSERT_EQUAL_UINT16(37, p.nameLen);
    TEST_ASSERT_EQUAL_UINT16(29, p.valueLen);
    TEST_ASSERT_FALSE(dumlParamNameIs(p, "cam_status"));
}

void a_parameter_frame_failing_either_invariant_is_refused()
{
    // Both invariants hold on 2256 of 2256 captured frames, so a frame that
    // fails one is not this layout. Reading a name out of it anyway would
    // produce something that looks like a parameter and is not.
    TEST_ASSERT_FALSE(paramParsesWithByte(11, kParamCamStatusVideo[11] + 1)); // total, so total + 13 != len
    TEST_ASSERT_FALSE(paramParsesWithByte(31, kParamCamStatusVideo[31] + 1)); // vlen, so the value overruns
    TEST_ASSERT_FALSE(paramParsesWithByte(1, 0x07));                          // not the push form
}

void cam_status_byte_4_is_the_mode_and_byte_3_leads_it_by_one_frame()
{
    // The three frames are consecutive cam_status members of one captured run,
    // across a commanded Video -> Photo change. In the middle one byte 3 and
    // byte 4 DISAGREE; in the ordered capture that is a one-frame lag, and
    // byte 4 then holds the commanded code for the rest of the window.
    struct Row
    {
        const uint8_t *frame;
        size_t len;
        uint8_t mode;
        uint8_t subState;
    };
    static const Row kRows[] = {
        {kParamCamStatusVideo, sizeof(kParamCamStatusVideo), kDumlModeVideo, 1},
        {kParamCamStatusLagging, sizeof(kParamCamStatusLagging), kDumlModeVideo, 0}, // byte 3 moved, byte 4 not yet
        {kParamCamStatusPhoto, sizeof(kParamCamStatusPhoto), kDumlModePhoto, 0},
    };

    for (const Row &r : kRows)
    {
        DumlParam p;
        DumlCamMode m;
        TEST_ASSERT_TRUE(dumlParseParam(r.frame, (uint16_t)r.len, p));
        TEST_ASSERT_TRUE(dumlParamCamMode(p, m));
        TEST_ASSERT_EQUAL_UINT8(r.mode, m.mode);
        TEST_ASSERT_EQUAL_UINT8(r.subState, m.subState);
    }
}

void cam_storage_carries_the_two_figures_the_owner_read_off_the_camera()
{
    // A captured cam_storage member of the mode run, whole. The two figures are
    // the ones the owner read off the camera's screen during that session, and
    // this is the assertion that keeps an offset from drifting away from them.
    DumlParam p;
    DumlCamStorage s;
    TEST_ASSERT_TRUE(dumlParseParam(kParamCamStorage, sizeof(kParamCamStorage), p));
    TEST_ASSERT_TRUE(dumlParamCamStorage(p, s));
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(49152, s.cameraFreeMib, "the screen read 48.0G");
    TEST_ASSERT_EQUAL_UINT16_MESSAGE(3484, s.videoSeconds, "the screen read 58MIN");

    // The count the camera was computing and not displaying in this run. It is
    // the same field that reads 3037 once JPEG+RAW makes Mimo show one.
    TEST_ASSERT_EQUAL_UINT32(40656, s.remainingPhotos);

    // 49152 MiB is 48 GiB to the byte, and 3484 s truncates to the displayed
    // 58 min -- the two conversions the OSD's Camera Media element would
    // perform.
    TEST_ASSERT_EQUAL_UINT32(48, s.cameraFreeMib / 1024);
    TEST_ASSERT_EQUAL_UINT32(58, s.videoSeconds / 60);
}

void the_photo_count_is_anchored_and_appears_in_both_frames()
{
    // 3037 was on the camera's screen. cam_storage carried it in all 189
    // parameter frames of that run and 0x02/0x80 in all 753, so element 2's
    // photo capacity needs no dependency on the 55 Hz push.
    DumlParam p;
    p.index = 0;
    p.name = "cam_storage";
    p.nameLen = 11;
    p.value = kCamStorageValueCounted;
    p.valueLen = (uint16_t)sizeof(kCamStorageValueCounted);

    DumlCamStorage s;
    TEST_ASSERT_TRUE(dumlParamCamStorage(p, s));
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(3037, s.remainingPhotos, "Mimo displayed 3037");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(49152, s.cameraFreeMib, "the camera's own store, unchanged");
    TEST_ASSERT_EQUAL_UINT16_MESSAGE(3484, s.videoSeconds, "the video figure, unchanged");

    uint16_t photos = 0;
    TEST_ASSERT_TRUE(dumlCamStatusRemainingPhotos(kCamStatusCounted, sizeof(kCamStatusCounted), photos));
    TEST_ASSERT_EQUAL_UINT16_MESSAGE(3037, photos, "the status frame disagreed with the stream");

    // Same run, same instant: the two frames are one figure read two ways.
    TEST_ASSERT_EQUAL_UINT32(s.remainingPhotos, (uint32_t)photos);
}

void the_dock_store_is_never_what_the_camera_reports()
{
    // Pinned on the one capture that could break it. These bytes were taken with the Vision Dock attached, so the dock's pair is
    // populated right beside the camera's -- decoding the wrong offset, or
    // adding the two, would pass unnoticed on any undocked vector because the
    // dock's fields are zero there.
    DumlParam p;
    p.index = 0;
    p.name = "cam_storage";
    p.nameLen = 11;
    p.value = kCamStorageValueCounted;
    p.valueLen = (uint16_t)sizeof(kCamStorageValueCounted);

    // The vector really is a docked one; without this the test proves nothing.
    const uint32_t dockTotal = le32(kCamStorageValueCounted + 6);
    const uint32_t dockFree = le32(kCamStorageValueCounted + 10);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(kDockTotalMib, dockTotal, "this vector is not a docked one");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(kDockFreeMib, dockFree, "this vector is not a docked one");

    DumlCamStorage s;
    TEST_ASSERT_TRUE(dumlParamCamStorage(p, s));
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(49152, s.cameraFreeMib, "the camera's own store");
    TEST_ASSERT_TRUE_MESSAGE(s.cameraFreeMib != kDockFreeMib, "the dock's store was reported");
    TEST_ASSERT_TRUE_MESSAGE(s.cameraFreeMib != kDockFreeMib + 49152, "the two stores were summed");
}

void a_storage_value_too_short_for_the_fields_read_is_refused()
{
    // Truncated one byte below the u16 at @36. The name still matches, so this
    // is the length guard and nothing else answering.
    uint8_t shortened[sizeof(kParamCamStorage) - 3];
    DumlParam p;
    DumlCamStorage s;
    memcpy(shortened, kParamCamStorage, sizeof(shortened));
    shortened[11] = (uint8_t)(shortened[11] - 3); // total, low byte
    shortened[32] = (uint8_t)(shortened[32] - 3); // vlen, low byte
    TEST_ASSERT_TRUE(dumlParseParam(shortened, (uint16_t)sizeof(shortened), p));
    TEST_ASSERT_FALSE(dumlParamCamStorage(p, s));
}

void storage_is_read_from_cam_storage_and_from_nothing_else()
{
    DumlParam p;
    DumlCamStorage s;
    TEST_ASSERT_TRUE(dumlParseParam(kParamCamStatusVideo, sizeof(kParamCamStatusVideo), p));
    TEST_ASSERT_FALSE(dumlParamCamStorage(p, s));
}

void the_mode_is_read_from_cam_status_and_from_nothing_else()
{
    DumlParam p;
    DumlCamMode m;
    TEST_ASSERT_TRUE(dumlParseParam(kParamLongName, sizeof(kParamLongName), p));
    TEST_ASSERT_FALSE(dumlParamCamMode(p, m));
}

// ---- status and battery -----------------------------------------------------

void the_recording_bit_and_the_elapsed_counter()
{
    bool rec = true;
    uint16_t sec = 0xFFFF;

    TEST_ASSERT_TRUE(dumlCamStatusRecording(kStatusIdle, sizeof(kStatusIdle), rec));
    TEST_ASSERT_FALSE(rec);
    TEST_ASSERT_TRUE(dumlCamStatusElapsed(kStatusIdle, sizeof(kStatusIdle), sec));
    TEST_ASSERT_EQUAL_UINT16(0, sec);

    // No captured payload of a RECORDING camera exists: the step-4 run printed
    // its status parsed and never saved the raw bytes, so this pair is
    // CONSTRUCTED from the documented layout rather than lifted from the wire.
    // It tests our bit and offset arithmetic and nothing about the camera; a
    // captured recording payload is owed (see the record's "What is owed").
    uint8_t recording[sizeof(kStatusIdle)];
    memcpy(recording, kStatusIdle, sizeof(recording));
    recording[0] = kDumlStateRecording;
    recording[29] = 0x0B; // 11 s, the last count the step-4 run reached
    recording[30] = 0x00;
    TEST_ASSERT_TRUE(dumlCamStatusRecording(recording, sizeof(recording), rec));
    TEST_ASSERT_TRUE(rec);
    TEST_ASSERT_TRUE(dumlCamStatusElapsed(recording, sizeof(recording), sec));
    TEST_ASSERT_EQUAL_UINT16(11, sec);

    // Finalising sets the SAME bit 7. Reading only the documented bit therefore
    // says "recording" for the half second after the stop was acknowledged,
    // while the camera has already cleared the counter -- REC against a timer
    // that has gone back to zero.
    // Bit 6 is what tells them apart, and both readings are reported.
    bool fin = false;
    TEST_ASSERT_TRUE(dumlCamStatusFinalising(recording, sizeof(recording), fin));
    TEST_ASSERT_FALSE(fin);

    recording[0] = kDumlStateFinalising;
    TEST_ASSERT_TRUE(dumlCamStatusRecording(recording, sizeof(recording), rec));
    TEST_ASSERT_TRUE(rec); // the documented bit, reported as documented
    TEST_ASSERT_TRUE(dumlCamStatusFinalising(recording, sizeof(recording), fin));
    TEST_ASSERT_TRUE(fin); // and the state that qualifies it

    recording[0] = kDumlStateIdle;
    TEST_ASSERT_TRUE(dumlCamStatusFinalising(recording, sizeof(recording), fin));
    TEST_ASSERT_FALSE(fin);
}

void a_status_payload_too_short_for_the_counter_is_refused()
{
    uint16_t sec = 0xFFFF;
    TEST_ASSERT_FALSE(dumlCamStatusElapsed(kStatusIdle, 30, sec));
    TEST_ASSERT_EQUAL_UINT16(0xFFFF, sec);
}

void the_battery_percentage_is_byte_20()
{
    uint8_t pc = 0;
    TEST_ASSERT_TRUE(dumlBatteryPercent(kBattery98, sizeof(kBattery98), pc));
    TEST_ASSERT_EQUAL_UINT8(98, pc);
    TEST_ASSERT_TRUE(dumlBatteryPercent(kBattery74, sizeof(kBattery74), pc));
    TEST_ASSERT_EQUAL_UINT8(74, pc);

    uint8_t bad[sizeof(kBattery98)];
    memcpy(bad, kBattery98, sizeof(bad));
    bad[20] = 200;
    TEST_ASSERT_FALSE(dumlBatteryPercent(bad, sizeof(bad), pc));
    TEST_ASSERT_EQUAL_UINT8(74, pc); // untouched by the refusal
}

// ---- the advertisement ------------------------------------------------------

// The company id and the model byte, as NimBLE presents the field. The
// first fixture is the bench camera's recorded response; the negatives are a
// field one byte short of the model byte, another company's, and another DJI
// company id carrying the same model byte.
static const uint8_t kGoProField[] = {0xf2, 0x02, 0x02, 0x01};

void the_company_id_and_model_byte_identify_a_nano()
{
    const uint8_t recorded[] = {0xaa, 0x08, 0x19, 0x00, 0x40, 0x88,
                                0x29, 0x85, 0xa5, 0xb0, 0xbb, 0x02};
    TEST_ASSERT_TRUE(dumlClassifyManufacturer(recorded, sizeof(recorded)));
    TEST_ASSERT_TRUE(dumlClassifyManufacturer(recorded, 3));

    TEST_ASSERT_FALSE(dumlClassifyManufacturer(recorded, 2));
    TEST_ASSERT_FALSE(dumlClassifyManufacturer(nullptr, 0));

    const uint8_t otherModel[] = {0xaa, 0x08, 0x1a, 0x00};
    const uint8_t xtra[] = {0xaa, 0xf7, 0x19, 0x00};
    TEST_ASSERT_FALSE(dumlClassifyManufacturer(kGoProField, sizeof(kGoProField)));
    TEST_ASSERT_FALSE(dumlClassifyManufacturer(otherModel, sizeof(otherModel)));
    TEST_ASSERT_FALSE(dumlClassifyManufacturer(xtra, sizeof(xtra)));
}

// One identity per board, derived from its address and never from a
// field the user can change. The address here is this bench Super Mini's, in
// the stack's little-endian order; the text spells it the way it is printed.
void the_pairing_identifier_is_derived_from_the_boards_address()
{
    const uint8_t board[6] = {0xbb, 0xb0, 0xa5, 0x85, 0x29, 0x88};
    char id[kDumlIdentifierChars + 1];

    TEST_ASSERT_TRUE(dumlBridgeIdentifier(board, id, sizeof(id)));
    TEST_ASSERT_EQUAL_STRING("triklet-882985A5B0BB", id);
    TEST_ASSERT_EQUAL_UINT32(kDumlIdentifierChars, strlen(id));

    // Derived twice, the same both times: the camera is asked to remember one
    // string, and a retry under another reads there as a second bridge.
    char again[kDumlIdentifierChars + 1];
    TEST_ASSERT_TRUE(dumlBridgeIdentifier(board, again, sizeof(again)));
    TEST_ASSERT_EQUAL_STRING(id, again);

    // A different board is a different identity, down to one bit of address.
    const uint8_t other[6] = {0xba, 0xb0, 0xa5, 0x85, 0x29, 0x88};
    TEST_ASSERT_TRUE(dumlBridgeIdentifier(other, again, sizeof(again)));
    TEST_ASSERT_EQUAL_STRING("triklet-882985A5B0BA", again);

    // A buffer that cannot hold it is refused and left alone, so a caller can
    // tell an underived identifier from a derived one.
    char small[kDumlIdentifierChars] = {0};
    TEST_ASSERT_FALSE(dumlBridgeIdentifier(board, small, sizeof(small)));
    TEST_ASSERT_EQUAL_UINT32(0, strlen(small));
    TEST_ASSERT_FALSE(dumlBridgeIdentifier(nullptr, id, sizeof(id)));
}

// The identifier still has to fit the frame the bind sends. It is longer than
// the string every captured run used, and the builder's bound is what says so.
void a_derived_identifier_fits_the_pairing_frame()
{
    const uint8_t board[6] = {0xbb, 0xb0, 0xa5, 0x85, 0x29, 0x88};
    char id[kDumlIdentifierChars + 1];
    TEST_ASSERT_TRUE(dumlBridgeIdentifier(board, id, sizeof(id)));

    uint8_t frame[64];
    uint16_t n = 0;
    TEST_ASSERT_TRUE(dumlBuildSetPairingPin(id, "osmo", 1, frame, sizeof(frame), n));
    // kDumlOverhead + [len]identifier + [len]token, and the command bytes are
    // already counted in the overhead.
    TEST_ASSERT_EQUAL_UINT16(kDumlOverhead + 1 + kDumlIdentifierChars + 1 + 4, n);
    TEST_ASSERT_EQUAL_UINT8(kDumlIdentifierChars, frame[11]);
    TEST_ASSERT_EQUAL_MEMORY(id, &frame[12], kDumlIdentifierChars);
}

void the_advertised_state_byte_is_read_and_an_unrecorded_one_is_refused()
{
    const uint8_t awake[] = {0xAA, 0x08, 0x00, 0x00, kDumlAdvAwake};
    const uint8_t asleep[] = {0xAA, 0x08, 0x00, 0x00, kDumlAdvAsleep};
    const uint8_t other[] = {0xAA, 0x08, 0x00, 0x00, 0x09};

    bool up = false;
    TEST_ASSERT_TRUE(dumlAdvertisedAwake(awake, sizeof(awake), up));
    TEST_ASSERT_TRUE(up);
    TEST_ASSERT_TRUE(dumlAdvertisedAwake(asleep, sizeof(asleep), up));
    TEST_ASSERT_FALSE(up);

    // A third value has never been observed. Folding it into "asleep" would put
    // a camera in an unrecorded state on the OSD as a confident answer.
    TEST_ASSERT_FALSE(dumlAdvertisedAwake(other, sizeof(other), up));
    TEST_ASSERT_FALSE(dumlAdvertisedAwake(nullptr, 0, up));
}

// ---- Burst: the photo sub-mode ----------------------------------------------

void the_sub_mode_setter_is_the_bytes_that_set_the_camera_both_ways()
{
    uint8_t buf[32];
    uint16_t n = 0;
    bool ok = dumlBuildPhotoSubMode(true, 8, buf, sizeof(buf), n);
    expectFrame(ok, buf, n, kSubModeBurst, sizeof(kSubModeBurst));
    ok = dumlBuildPhotoSubMode(false, 10, buf, sizeof(buf), n);
    expectFrame(ok, buf, n, kSubModeSingle, sizeof(kSubModeSingle));

    // The model's burst constant, 9 frames in 3 s, which the frame above
    // carries.
    TEST_ASSERT_EQUAL_UINT32(3000, kDumlBurstDurationMs);
    TEST_ASSERT_EQUAL_UINT8(9, kDumlBurstCount);
}

void photo_state_reads_single_and_multiple_from_byte_zero()
{
    // cam_status @0 as the captures show it: 01 idle, 09 through our still,
    // 11 through a body burst, 81 recording.
    uint8_t payload[60] = {0};
    uint8_t state = 0xFF;
    payload[0] = 0x01;
    TEST_ASSERT_TRUE(dumlCamStatusPhotoState(payload, sizeof payload, state));
    TEST_ASSERT_EQUAL_UINT8(kDumlPhotoStateIdle, state);
    payload[0] = 0x09;
    TEST_ASSERT_TRUE(dumlCamStatusPhotoState(payload, sizeof payload, state));
    TEST_ASSERT_EQUAL_UINT8(kDumlPhotoStateSingle, state);
    payload[0] = 0x11;
    TEST_ASSERT_TRUE(dumlCamStatusPhotoState(payload, sizeof payload, state));
    TEST_ASSERT_EQUAL_UINT8(kDumlPhotoStateMultiple, state);
    payload[0] = 0x81;
    TEST_ASSERT_TRUE(dumlCamStatusPhotoState(payload, sizeof payload, state));
    TEST_ASSERT_EQUAL_UINT8(kDumlPhotoStateIdle, state);
    TEST_ASSERT_FALSE(dumlCamStatusPhotoState(payload, 0, state));
}

void the_photo_dial_is_burst_only_when_the_sub_mode_is_known_to_be()
{
    TEST_ASSERT_EQUAL(CameraMode::Video, dumlModeToCameraMode(kDumlModeVideo, DumlPhotoSubMode::Burst));
    TEST_ASSERT_EQUAL(CameraMode::Photo, dumlModeToCameraMode(kDumlModePhoto, DumlPhotoSubMode::Single));
    TEST_ASSERT_EQUAL(CameraMode::Burst, dumlModeToCameraMode(kDumlModePhoto, DumlPhotoSubMode::Burst));
    TEST_ASSERT_EQUAL_MESSAGE(CameraMode::Photo, dumlModeToCameraMode(kDumlModePhoto, DumlPhotoSubMode::Unknown),
                              "an unknown sub-mode was reported as something the camera never said");
    TEST_ASSERT_EQUAL(CameraMode::Other, dumlModeToCameraMode(0x00, DumlPhotoSubMode::Burst));   // Slo-Mo
    TEST_ASSERT_EQUAL(CameraMode::Other, dumlModeToCameraMode(0x02, DumlPhotoSubMode::Unknown)); // TimeLapse
    TEST_ASSERT_EQUAL(CameraMode::Other, dumlModeToCameraMode(0x28, DumlPhotoSubMode::Single));  // SuperNight
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(the_crcs_agree_with_a_frame_this_campaign_did_not_make);
    RUN_TEST(record_start_and_stop_are_the_bytes_that_drove_the_camera);
    RUN_TEST(the_still_is_a_different_command_from_the_record_control);
    RUN_TEST(mode_and_wake_are_the_bytes_that_drove_the_camera);
    RUN_TEST(a_built_frame_parses_back_to_what_built_it);
    RUN_TEST(a_corrupt_frame_is_invalid_and_yields_no_payload);
    RUN_TEST(a_frame_declaring_more_than_arrived_is_no_frame);
    RUN_TEST(trailing_bytes_after_a_frame_do_not_break_its_crc);
    RUN_TEST(the_response_bit_separates_answers_from_requests);
    RUN_TEST(the_status_frame_carries_the_mode_and_both_capacities);
    RUN_TEST(a_status_frame_is_refused_only_by_the_field_it_is_too_short_for);
    RUN_TEST(the_status_frame_free_space_agrees_with_cam_storage);
    RUN_TEST(an_unsent_mode_code_is_refused);
    RUN_TEST(a_frame_that_would_not_fit_is_refused_without_writing);
    RUN_TEST(the_session_frames_are_the_bytes_that_opened_every_session);
    RUN_TEST(a_pairing_pin_that_does_not_fit_is_refused_without_writing);
    RUN_TEST(the_pairing_status_claims_only_the_two_codes_seen);
    RUN_TEST(the_parameter_frame_layout_holds_on_captured_frames);
    RUN_TEST(a_parameter_frame_failing_either_invariant_is_refused);
    RUN_TEST(cam_status_byte_4_is_the_mode_and_byte_3_leads_it_by_one_frame);
    RUN_TEST(the_mode_is_read_from_cam_status_and_from_nothing_else);
    RUN_TEST(cam_storage_carries_the_two_figures_the_owner_read_off_the_camera);
    RUN_TEST(the_photo_count_is_anchored_and_appears_in_both_frames);
    RUN_TEST(the_dock_store_is_never_what_the_camera_reports);
    RUN_TEST(a_storage_value_too_short_for_the_fields_read_is_refused);
    RUN_TEST(storage_is_read_from_cam_storage_and_from_nothing_else);
    RUN_TEST(the_recording_bit_and_the_elapsed_counter);
    RUN_TEST(a_status_payload_too_short_for_the_counter_is_refused);
    RUN_TEST(the_battery_percentage_is_byte_20);
    RUN_TEST(the_pairing_identifier_is_derived_from_the_boards_address);
    RUN_TEST(a_derived_identifier_fits_the_pairing_frame);
    RUN_TEST(the_company_id_and_model_byte_identify_a_nano);
    RUN_TEST(the_advertised_state_byte_is_read_and_an_unrecorded_one_is_refused);
    RUN_TEST(the_sub_mode_setter_is_the_bytes_that_set_the_camera_both_ways);
    RUN_TEST(photo_state_reads_single_and_multiple_from_byte_zero);
    RUN_TEST(the_photo_dial_is_burst_only_when_the_sub_mode_is_known_to_be);
    return UNITY_END();
}
