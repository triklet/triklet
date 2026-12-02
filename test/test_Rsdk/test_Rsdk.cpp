// DJI R-SDK byte layer. Every transmitted vector is a frame an Osmo Action 6
// answered; every received one is the camera's own.

#include <string.h>

#include <unity.h>

#include "RsdkProtocol.h"

void setUp() {}
void tearDown() {}

namespace
{
// The probe's identity: device id "CBP1", address 02:63:62:70:72:31, as the stack holds it.
const uint32_t kProbeId = 0x31504243;
const uint8_t kProbeAddr[6] = {0x31, 0x72, 0x70, 0x62, 0x63, 0x02};

// Run 3: the connection request (verify 0, code 7191, seq 8526) and the camera's reply and verdict.
const uint8_t kConnectRequest[] = {0xaa, 0x33, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x4e, 0x21, 0x6c, 0x07, 0x00,
                                   0x19, 0x43, 0x42, 0x50, 0x31, 0x06, 0x02, 0x63, 0x62, 0x70, 0x72, 0x31, 0x00,
                                   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                   0x00, 0x00, 0x17, 0x1c, 0x00, 0x00, 0x00, 0x00, 0x9a, 0x60, 0xe7, 0x02};
const uint8_t kConnectReply[] = {0xaa, 0x1b, 0x00, 0x20, 0x00, 0x00, 0x00, 0x00, 0x4e, 0x21, 0x90, 0x04, 0x00, 0x19,
                                 0x55, 0xff, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x13, 0xe5, 0x3c, 0xbb};
const uint8_t kVerdictAllowed[] = {0xaa, 0x33, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0xa3, 0x00, 0xe1, 0x4f, 0x00,
                                   0x19, 0x55, 0xff, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                   0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x37, 0x22, 0x98, 0xc5};
const uint8_t kConnectAck[] = {0xaa, 0x1b, 0x00, 0x20, 0x00, 0x00, 0x00, 0x00, 0xa3, 0x00, 0x1d, 0x4c, 0x00, 0x19,
                               0x43, 0x42, 0x50, 0x31, 0x00, 0x00, 0x00, 0x00, 0x00, 0xbc, 0xfa, 0x13, 0xb4};
const uint8_t kSubscribe[] = {0xaa, 0x18, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x50, 0x21, 0x8f, 0x56,
                              0x1d, 0x05, 0x03, 0x14, 0x00, 0x00, 0x00, 0x00, 0x0c, 0x25, 0xed, 0xb5};
const uint8_t kSubscribeReply[] = {0xaa, 0x17, 0x00, 0x20, 0x00, 0x00, 0x00, 0x00, 0x50, 0x21, 0xcc, 0xa4,
                                   0x1d, 0x05, 0x00, 0x00, 0x00, 0x00, 0x00, 0x26, 0x51, 0x80, 0x99};
const uint8_t kToPhoto[] = {0xaa, 0x1b, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x51, 0x21, 0x9a, 0x36, 0x1d, 0x04,
                            0x00, 0x00, 0x33, 0xff, 0x05, 0x01, 0x47, 0x39, 0x36, 0xc0, 0xaf, 0xed, 0xa9};
// The mode switch's reply, under the record id, with reserved bytes filled.
const uint8_t kToPhotoReply[] = {0xaa, 0x13, 0x00, 0x20, 0x00, 0x41, 0x40, 0x31, 0x51, 0x21,
                                 0x87, 0xf4, 0x1d, 0x03, 0x00, 0x77, 0xcd, 0xbf, 0x97};
const uint8_t kRecordKey[] = {0xaa, 0x16, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x52, 0x21, 0xc2,
                              0x56, 0x00, 0x11, 0x01, 0x01, 0x00, 0x00, 0xe5, 0x1c, 0x2d, 0x5f};
// Run 2: record start and stop, seq 8148 and 8149.
const uint8_t kRecordStart[] = {0xaa, 0x1b, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0xd4, 0x1f, 0x79, 0x76, 0x1d, 0x03,
                                0x00, 0x00, 0xff, 0x33, 0x00, 0x00, 0x00, 0x00, 0x00, 0x89, 0x8f, 0x6c, 0xdc};
const uint8_t kRecordStop[] = {0xaa, 0x1b, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0xd5, 0x1f, 0x78, 0xe6, 0x1d, 0x03,
                               0x00, 0x00, 0xff, 0x33, 0x01, 0x00, 0x00, 0x00, 0x00, 0x48, 0x26, 0xbe, 0xe9};
// Status pushes: recording in Video at 1 s with 7303 s left and 90 %; Photo with 33062 photos; asleep.
const uint8_t kStatusRecording[] = {0xaa, 0x38, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x70, 0x82, 0x7c, 0x2e, 0x1d, 0x02,
                                    0x01, 0x03, 0x7d, 0x06, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                    0x00, 0xe5, 0xcd, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x87, 0x1c, 0x00, 0x00, 0x00,
                                    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x5a, 0xe6, 0x29, 0x51, 0xa9};
const uint8_t kStatusPhoto[] = {0xaa, 0x38, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0xe0, 0x5e, 0x11, 0xb7, 0x1d, 0x02,
                                0x05, 0x01, 0x03, 0x01, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00,
                                0x00, 0xe1, 0xcd, 0x01, 0x00, 0x26, 0x81, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x59, 0x1b, 0xe0, 0xed, 0x0b};
const uint8_t kStatusAsleep[] = {0xaa, 0x38, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x7a, 0x7c, 0xfb, 0x0e, 0x1d, 0x02,
                                 0x01, 0x01, 0x7d, 0x06, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00,
                                 0x00, 0xe1, 0xcd, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x87, 0x1c, 0x00, 0x00, 0x00,
                                 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x59, 0xa2, 0x00, 0x6a, 0x84};

void built(const uint8_t *want, size_t wantLen, bool ok, const uint8_t *got, uint16_t gotLen)
{
    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_EQUAL_UINT16(wantLen, gotLen);
    TEST_ASSERT_EQUAL_MEMORY(want, got, wantLen);
}

void parsed(const uint8_t *data, size_t len, RsdkFrame &f)
{
    TEST_ASSERT_EQUAL(RsdkParseResult::ValidFrame, rsdkParse(data, (uint16_t)len, f));
    TEST_ASSERT_EQUAL_UINT16(len, f.frameLen);
}

void the_self_test_passes_on_a_frame_the_camera_built()
{
    TEST_ASSERT_TRUE(rsdkSelfTest());
}

void the_connection_request_and_acknowledgement_match_the_wire()
{
    uint8_t out[64];
    uint16_t n = 0;
    bool ok = rsdkBuildConnectRequest(kProbeId, kProbeAddr, kRsdkVerifyNone, 7191, 8526, out, sizeof out, n);
    built(kConnectRequest, sizeof kConnectRequest, ok, out, n);
    TEST_ASSERT_FALSE(rsdkBuildConnectRequest(kProbeId, kProbeAddr, kRsdkVerifyNone, 7191, 8526, out, 50, n));
    ok = rsdkBuildConnectAck(kProbeId, 0xa3, out, sizeof out, n);
    built(kConnectAck, sizeof kConnectAck, ok, out, n);

    RsdkFrame f;
    parsed(kConnectReply, sizeof kConnectReply, f);
    TEST_ASSERT_TRUE(f.response());
    TEST_ASSERT_EQUAL_UINT16(8526, f.seq);
    uint32_t id = 0;
    uint8_t ret = 9;
    TEST_ASSERT_TRUE(rsdkConnectReply(f.payload, f.payloadLen, id, ret));
    TEST_ASSERT_EQUAL_HEX32(0xFF55, id);
    TEST_ASSERT_EQUAL_UINT8(0, ret);

    parsed(kVerdictAllowed, sizeof kVerdictAllowed, f);
    TEST_ASSERT_FALSE(f.response());
    TEST_ASSERT_EQUAL_UINT16(0xa3, f.seq);
    bool allowed = false;
    TEST_ASSERT_TRUE(rsdkConnectVerdict(f.payload, f.payloadLen, id, allowed));
    TEST_ASSERT_TRUE(allowed);
    TEST_ASSERT_EQUAL_HEX32(0xFF55, id);
    // Rejected is data 1; a request that is not a verdict is refused.
    uint8_t rejected[33];
    memcpy(rejected, f.payload, 33);
    rejected[27] = 1;
    TEST_ASSERT_TRUE(rsdkConnectVerdict(rejected, 33, id, allowed));
    TEST_ASSERT_FALSE(allowed);
    rejected[26] = kRsdkVerifyPrompt;
    TEST_ASSERT_FALSE(rsdkConnectVerdict(rejected, 33, id, allowed));
    TEST_ASSERT_FALSE(rsdkConnectReply(f.payload, 4, id, ret));
}

void the_bridge_identity_is_derived_from_its_address()
{
    const uint8_t board[6] = {0x96, 0x8e, 0x84, 0x72, 0xda, 0x90};
    TEST_ASSERT_EQUAL_HEX32(0x54848e96, rsdkBridgeDeviceId(board));
    uint8_t out[64];
    uint16_t n = 0;
    TEST_ASSERT_TRUE(rsdkBuildConnectRequest(rsdkBridgeDeviceId(board), board, kRsdkVerifyPrompt, 1234, 1, out, sizeof out, n));
    TEST_ASSERT_EQUAL_UINT16(51, n);
    const uint8_t field[7] = {0x06, 0x90, 0xda, 0x72, 0x84, 0x8e, 0x96}; // as printed
    TEST_ASSERT_EQUAL_MEMORY(field, out + 18, sizeof field);
    TEST_ASSERT_EQUAL_UINT8(kRsdkVerifyPrompt, out[40]);
    TEST_ASSERT_EQUAL_UINT16(1234, (uint16_t)(out[41] | (out[42] << 8)));
}

void the_commands_match_the_wire()
{
    uint8_t out[64];
    uint16_t n = 0;
    bool ok = rsdkBuildSubscribe(8528, out, sizeof out, n);
    built(kSubscribe, sizeof kSubscribe, ok, out, n);
    ok = rsdkBuildSetMode(CameraMode::Photo, 8529, out, sizeof out, n);
    built(kToPhoto, sizeof kToPhoto, ok, out, n);
    ok = rsdkBuildKeyPress(kRsdkKeyRecord, 8530, out, sizeof out, n);
    built(kRecordKey, sizeof kRecordKey, ok, out, n);
    ok = rsdkBuildRecord(true, 8148, out, sizeof out, n);
    built(kRecordStart, sizeof kRecordStart, ok, out, n);
    ok = rsdkBuildRecord(false, 8149, out, sizeof out, n);
    built(kRecordStop, sizeof kRecordStop, ok, out, n);
    TEST_ASSERT_FALSE(rsdkBuildSetMode(CameraMode::Burst, 1, out, sizeof out, n));
    TEST_ASSERT_FALSE(rsdkBuildRecord(true, 1, out, 26, n));
}

// A reply is matched by its sequence number: the mode switch is answered under the record id.
void a_reply_carries_its_sequence_number_and_result()
{
    RsdkFrame f;
    parsed(kToPhotoReply, sizeof kToPhotoReply, f);
    TEST_ASSERT_TRUE(f.response());
    TEST_ASSERT_EQUAL_UINT16(8529, f.seq);
    TEST_ASSERT_EQUAL_HEX8(kRsdkSetCamera, f.cmdSet);
    TEST_ASSERT_EQUAL_HEX8(kRsdkIdRecord, f.cmdId);
    TEST_ASSERT_TRUE(rsdkReplyOk(f.payload, f.payloadLen));
    parsed(kSubscribeReply, sizeof kSubscribeReply, f);
    TEST_ASSERT_EQUAL_UINT16(8528, f.seq);
    TEST_ASSERT_TRUE(rsdkReplyOk(f.payload, f.payloadLen));
    const uint8_t declined[] = {0x01};
    TEST_ASSERT_FALSE(rsdkReplyOk(declined, 1));
    TEST_ASSERT_FALSE(rsdkReplyOk(declined, 0));
}

void a_corrupt_frame_yields_nothing_and_a_short_one_is_no_frame()
{
    uint8_t bad[sizeof kToPhotoReply];
    memcpy(bad, kToPhotoReply, sizeof bad);
    bad[14] = 0x01; // the result, under the CRC-32
    RsdkFrame f;
    TEST_ASSERT_EQUAL(RsdkParseResult::InvalidFrame, rsdkParse(bad, sizeof bad, f));
    TEST_ASSERT_NULL(f.payload);
    memcpy(bad, kToPhotoReply, sizeof bad);
    bad[8] = 0x52; // the sequence number, under the CRC-16
    TEST_ASSERT_EQUAL(RsdkParseResult::InvalidFrame, rsdkParse(bad, sizeof bad, f));
    TEST_ASSERT_EQUAL(RsdkParseResult::NoFrame, rsdkParse(kToPhotoReply, sizeof kToPhotoReply - 1, f));
    TEST_ASSERT_EQUAL(RsdkParseResult::NoFrame, rsdkParse(kToPhotoReply + 1, sizeof kToPhotoReply - 1, f));
    TEST_ASSERT_EQUAL(RsdkParseResult::NoFrame, rsdkParse(nullptr, 0, f));
    // Trailing bytes after a frame do not corrupt it.
    uint8_t two[sizeof kToPhotoReply + 4];
    memcpy(two, kToPhotoReply, sizeof kToPhotoReply);
    memset(two + sizeof kToPhotoReply, 0xaa, 4);
    parsed(two, sizeof kToPhotoReply, f);
    TEST_ASSERT_EQUAL(RsdkParseResult::ValidFrame, rsdkParse(two, sizeof two, f));
    TEST_ASSERT_EQUAL_UINT16(sizeof kToPhotoReply, f.frameLen);
}

void the_status_push_reads_the_fields_the_bridge_shows()
{
    RsdkFrame f;
    RsdkStatus s;
    parsed(kStatusRecording, sizeof kStatusRecording, f);
    TEST_ASSERT_FALSE(f.response());
    TEST_ASSERT_EQUAL_HEX8(kRsdkIdStatus, f.cmdId);
    TEST_ASSERT_TRUE(rsdkParseStatus(f.payload, f.payloadLen, s));
    TEST_ASSERT_EQUAL_HEX8(kRsdkModeVideo, s.mode);
    TEST_ASSERT_EQUAL_HEX8(kRsdkStatusShooting, s.status);
    TEST_ASSERT_EQUAL_UINT16(1, s.recordSeconds);
    TEST_ASSERT_EQUAL_UINT32(0, s.remainingPhotos);
    TEST_ASSERT_EQUAL_UINT32(7303, s.remainingSeconds);
    TEST_ASSERT_EQUAL_UINT8(0, s.powerMode);
    TEST_ASSERT_EQUAL_UINT8(90, s.battery);

    parsed(kStatusPhoto, sizeof kStatusPhoto, f);
    TEST_ASSERT_TRUE(rsdkParseStatus(f.payload, f.payloadLen, s));
    TEST_ASSERT_EQUAL_HEX8(kRsdkModePhoto, s.mode);
    TEST_ASSERT_EQUAL_UINT32(33062, s.remainingPhotos);
    TEST_ASSERT_EQUAL_UINT32(0, s.remainingSeconds);
    TEST_ASSERT_EQUAL_UINT8(89, s.battery);

    parsed(kStatusAsleep, sizeof kStatusAsleep, f);
    TEST_ASSERT_TRUE(rsdkParseStatus(f.payload, f.payloadLen, s));
    TEST_ASSERT_EQUAL_UINT8(kRsdkPowerAsleep, s.powerMode);
    TEST_ASSERT_FALSE(rsdkParseStatus(f.payload, kRsdkStatusMin - 1, s));

    TEST_ASSERT_EQUAL(CameraMode::Video, rsdkModeToCameraMode(kRsdkModeVideo));
    TEST_ASSERT_EQUAL(CameraMode::Photo, rsdkModeToCameraMode(kRsdkModePhoto));
    TEST_ASSERT_EQUAL(CameraMode::Other, rsdkModeToCameraMode(0x0A));
    TEST_ASSERT_EQUAL(CameraMode::Other, rsdkModeToCameraMode(0x00));
}

// The rig's broadcast to the bench camera, 88:29:85:DC:30:D2.
void the_wake_advert_matches_the_broadcast_that_woke_the_camera()
{
    const uint8_t camera[6] = {0xd2, 0x30, 0xdc, 0x85, 0x29, 0x88};
    const uint8_t wire[] = {0x0a, 0xff, 0x57, 0x4b, 0x50, 0xd2, 0x30, 0xdc, 0x85, 0x29, 0x88};
    uint8_t out[kRsdkWakeAdvertBytes];
    TEST_ASSERT_EQUAL_UINT8(sizeof wire, rsdkWakeAdvert(camera, out));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(wire, out, sizeof wire);
}
} // namespace

int main()
{
    UNITY_BEGIN();
    RUN_TEST(the_self_test_passes_on_a_frame_the_camera_built);
    RUN_TEST(the_connection_request_and_acknowledgement_match_the_wire);
    RUN_TEST(the_bridge_identity_is_derived_from_its_address);
    RUN_TEST(the_commands_match_the_wire);
    RUN_TEST(a_reply_carries_its_sequence_number_and_result);
    RUN_TEST(a_corrupt_frame_yields_nothing_and_a_short_one_is_no_frame);
    RUN_TEST(the_status_push_reads_the_fields_the_bridge_shows);
    RUN_TEST(the_wake_advert_matches_the_broadcast_that_woke_the_camera);
    return UNITY_END();
}
