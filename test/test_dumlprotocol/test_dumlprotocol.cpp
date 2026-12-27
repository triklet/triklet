#include <string.h>

#include <unity.h>

#include "DumlProtocol.h"

void setUp() {}
void tearDown() {}

namespace
{
static const uint8_t kRecordStart[] = {0x55, 0x0E, 0x04, 0x66, 0x02, 0x01, 0x00,
                                       0x03, 0x40, 0x02, 0x02, 0x01, 0xC4, 0x59};
static const uint8_t kRecordStop[] = {0x55, 0x0E, 0x04, 0x66, 0x02, 0x01, 0x00,
                                      0x04, 0x40, 0x02, 0x02, 0x00, 0x91, 0x78};
static const uint8_t kShootPhoto[] = {0x55, 0x0E, 0x04, 0x66, 0x02, 0x01, 0x00,
                                      0x06, 0x40, 0x02, 0x01, 0x01, 0xF8, 0x55};
static const uint8_t kToPhoto[] = {0x55, 0x0E, 0x04, 0x66, 0x02, 0x01, 0x00,
                                   0x04, 0x40, 0x02, 0xE1, 0x05, 0xCD, 0xEC};
static const uint8_t kToVideo[] = {0x55, 0x0E, 0x04, 0x66, 0x02, 0x01, 0x00,
                                   0x05, 0x40, 0x02, 0xE1, 0x01, 0xAD, 0xA1};
static const uint8_t kSubModeBurst[] = {0x55, 0x15, 0x04, 0xA9, 0x02, 0x01, 0x00, 0x08, 0x40, 0x02,
                                        0xFB, 0x01, 0x05, 0x00, 0xB8, 0x0B, 0x00, 0x00, 0x09,
                                        0xE8, 0x2F};
static const uint8_t kSubModeSingle[] = {0x55, 0x15, 0x04, 0xA9, 0x02, 0x01, 0x00, 0x0A, 0x40, 0x02,
                                         0xFB, 0x01, 0x05, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
                                         0xAA, 0x65};
static const uint8_t kWake[] = {0x55, 0x11, 0x04, 0x92, 0x02, 0x1C, 0x00,
                                0x02, 0x40, 0x53, 0x10, 0x00, 0x00, 0x00,
                                0x00, 0xDF, 0xBA};

static const uint8_t kSessionOpen[] = {0x55, 0x0F, 0x04, 0xA2, 0x02, 0xF0, 0x00,
                                       0x01, 0x40, 0x00, 0x2B, 0x04, 0x00, 0xAC, 0x54};
static const uint8_t kPairingPinSeq1[] = {
    0x55, 0x26, 0x04, 0xD1, 0x02, 0x07, 0x00, 0x01, 0x40, 0x07, 0x45,
    0x13, 0x74, 0x72, 0x69, 0x6B, 0x6C, 0x65, 0x74, 0x2D, 0x74, 0x65, 0x73, 0x74, 0x2D,
    0x63, 0x6C, 0x69, 0x65, 0x6E, 0x74,
    0x04, 0x6F, 0x73, 0x6D, 0x6F,
    0x12, 0xD4};
static const uint8_t kPairingPinSeq4[] = {
    0x55, 0x26, 0x04, 0xD1, 0x02, 0x07, 0x00, 0x04, 0x40, 0x07, 0x45,
    0x13, 0x74, 0x72, 0x69, 0x6B, 0x6C, 0x65, 0x74, 0x2D, 0x74, 0x65, 0x73, 0x74, 0x2D,
    0x63, 0x6C, 0x69, 0x65, 0x6E, 0x74,
    0x04, 0x6F, 0x73, 0x6D, 0x6F,
    0xD4, 0xD1};
static const uint8_t kApprovalSeq2[] = {0x55, 0x0E, 0x04, 0x66, 0x02, 0x07, 0x00,
                                        0x02, 0xC0, 0x07, 0x46, 0x00, 0x11, 0x2E};

static const uint8_t kParamCamStatusVideo[] = {
    0x02, 0x06, 0x00, 0x00, 0xD8, 0x94, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1D,
    0x00, 0x0A, 0x00, 0x63, 0x61, 0x6D, 0x5F, 0x73, 0x74, 0x61, 0x74, 0x75,
    0x73, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x09, 0x00, 0x00, 0x34, 0x70,
    0x01, 0x01, 0x00, 0x01, 0x00, 0x00};
static const uint8_t kParamCamStorage[] = {
    0x02, 0x06, 0x00, 0x00, 0xE1, 0x94, 0x00, 0x00, 0x00, 0x00, 0x00, 0x3D,
    0x00, 0x0B, 0x00, 0x63, 0x61, 0x6D, 0x5F, 0x73, 0x74, 0x6F, 0x72, 0x61,
    0x67, 0x65, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x28, 0x00, 0x11, 0x12,
    0x02, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x01, 0x01, 0xC0,
    0x00, 0x00, 0x00, 0xC0, 0x00, 0x00, 0xD0, 0x9E, 0x00, 0x00, 0x9C, 0x0D,
    0x00, 0x00};

static const uint8_t kCamStorageValueCounted[] = {
    0x11, 0x12, 0x02, 0x00, 0x00, 0x02, 0x5A, 0xED, 0x00, 0x00, 0x3F, 0xED,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x01,
    0x01, 0xC0, 0x00, 0x00, 0x00, 0xC0, 0x00, 0x00, 0xDD, 0x0B, 0x00, 0x00,
    0x9C, 0x0D, 0x00, 0x00};

static const uint32_t kDockTotalMib = 60762;
static const uint32_t kDockFreeMib = 60735;

static const uint8_t kCamStatusCounted[] = {
    0x01, 0x02, 0x80, 0x00, 0x00, 0x01, 0xC0, 0x00, 0x00, 0x00, 0xC0, 0x00,
    0x00, 0xDD, 0x0B, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x70, 0x00, 0x00,
    0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00};

static const uint8_t kCamStatusVideo[] = {
    0x01, 0x02, 0x80, 0x00, 0x01, 0x01, 0xC0, 0x00, 0x00, 0x7A, 0xBF, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x93, 0x0D, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x70, 0x00, 0x00,
    0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00};

static const uint8_t kParamCamStatusLagging[] = {
    0x02, 0x06, 0x00, 0x00, 0x19, 0x98, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1D,
    0x00, 0x0A, 0x00, 0x63, 0x61, 0x6D, 0x5F, 0x73, 0x74, 0x61, 0x74, 0x75,
    0x73, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x09, 0x00, 0x00, 0x34, 0x70,
    0x00, 0x01, 0x00, 0x01, 0x00, 0x00};
static const uint8_t kParamCamStatusPhoto[] = {
    0x02, 0x06, 0x00, 0x00, 0x3B, 0x98, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1D,
    0x00, 0x0A, 0x00, 0x63, 0x61, 0x6D, 0x5F, 0x73, 0x74, 0x61, 0x74, 0x75,
    0x73, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x09, 0x00, 0x00, 0x34, 0x70,
    0x00, 0x05, 0x00, 0x01, 0x00, 0x00};
static const uint8_t kParamLongName[] = {
    0x02, 0x06, 0x00, 0x00, 0x20, 0x95, 0x00, 0x00, 0x00, 0x00, 0x00, 0x4C,
    0x00, 0x25, 0x00, 0x63, 0x61, 0x6D, 0x63, 0x61, 0x70, 0x5F, 0x70, 0x68,
    0x6F, 0x74, 0x6F, 0x5F, 0x74, 0x69, 0x6D, 0x65, 0x5F, 0x6C, 0x69, 0x6D,
    0x69, 0x74, 0x65, 0x64, 0x5F, 0x62, 0x75, 0x72, 0x73, 0x74, 0x5F, 0x70,
    0x61, 0x72, 0x61, 0x6D, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1D, 0x00,
    0x01, 0x1A, 0x00, 0x05, 0x00, 0x00, 0x00, 0x00, 0x01, 0xE8, 0x03, 0x00,
    0x00, 0x05, 0xE8, 0x03, 0x00, 0x00, 0x0A, 0xB8, 0x0B, 0x00, 0x00, 0x0F,
    0xB8, 0x0B, 0x00, 0x00, 0x1E};

static const uint8_t kStatusIdle[] = {
    0x01, 0x02, 0x80, 0x00, 0x00, 0x01, 0xC0, 0x00, 0x00, 0x00, 0xC0, 0x00,
    0x00, 0xDD, 0x0B, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x70, 0x00, 0x00,
    0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00};

static const uint8_t kBattery98[] = {
    0x00, 0x43, 0x11, 0x00, 0x00, 0x13, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0xC2, 0x01, 0x00, 0x62, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x40, 0x04, 0x00, 0x00, 0x00, 0x01, 0x01};
static const uint8_t kBattery74[] = {
    0x00, 0x0D, 0x11, 0x00, 0x00, 0xCD, 0x05, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x9A, 0x01, 0x00, 0x4A, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x40, 0x04, 0x00, 0x00, 0x00, 0x01, 0x01};

static void expectFrame(bool built, const uint8_t *buf, uint16_t n, const uint8_t *want, size_t wantLen)
{
    TEST_ASSERT_TRUE(built);
    TEST_ASSERT_EQUAL_UINT16(wantLen, n);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(want, buf, n);
}

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static bool paramParsesWithByte(size_t at, uint8_t value)
{
    uint8_t bad[sizeof(kParamCamStatusVideo)];
    memcpy(bad, kParamCamStatusVideo, sizeof(bad));
    bad[at] = value;
    DumlParam p;
    return dumlParseParam(bad, sizeof(bad), p);
}

} // namespace

void the_crcs_agree_with_a_frame_this_campaign_did_not_make()
{
    TEST_ASSERT_TRUE(dumlSelfTest());
}

void record_start_and_stop_are_the_bytes_that_drove_the_camera()
{
    uint8_t buf[32];
    uint16_t n = 0;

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

    uint8_t rec[32];
    uint16_t rn = 0;
    TEST_ASSERT_TRUE(dumlBuildRecord(true, 6, rec, sizeof(rec), rn));
    TEST_ASSERT_EQUAL(rn, n);
    TEST_ASSERT_EQUAL_HEX8(kDumlIdRecord, rec[10]);
    TEST_ASSERT_EQUAL_HEX8(kDumlIdShootPhoto, buf[10]);
    for (uint16_t i = 0; i < rn; i++)
    {
        if (i != 10 && i < rn - 2)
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

    ok = dumlBuildWake(2, buf, sizeof(buf), n);
    expectFrame(ok, buf, n, kWake, sizeof(kWake));
}

void a_built_frame_parses_back_to_what_built_it()
{
    DumlFrame f;
    TEST_ASSERT_EQUAL(DumlParseResult::ValidFrame, dumlParse(kRecordStart, sizeof(kRecordStart), f));
    TEST_ASSERT_EQUAL_UINT8(kDumlSenderApp, f.sender);
    TEST_ASSERT_EQUAL_UINT8(kDumlRecvCamera, f.receiver);
    TEST_ASSERT_EQUAL_UINT16(3, f.seq);
    TEST_ASSERT_EQUAL_UINT8(kDumlRequest, f.flags);
    TEST_ASSERT_EQUAL_UINT8(0x02, f.cmdSet);
    TEST_ASSERT_EQUAL_UINT8(0x02, f.cmdId);
    TEST_ASSERT_EQUAL_UINT16(1, f.payloadLen);
    TEST_ASSERT_EQUAL_UINT8(0x01, f.payload[0]);
}

void a_corrupt_frame_is_invalid_and_yields_no_payload()
{
    uint8_t bad[sizeof(kRecordStart)];
    memcpy(bad, kRecordStart, sizeof(bad));
    bad[11] ^= 0xFF;

    DumlFrame f;
    f.payload = bad;
    TEST_ASSERT_EQUAL(DumlParseResult::InvalidFrame, dumlParse(bad, sizeof(bad), f));
    TEST_ASSERT_NULL(f.payload);
    TEST_ASSERT_EQUAL_UINT16(0, f.payloadLen);
    TEST_ASSERT_EQUAL_UINT8(0, f.cmdSet);

    memcpy(bad, kRecordStart, sizeof(bad));
    bad[3] ^= 0x01;
    TEST_ASSERT_EQUAL(DumlParseResult::InvalidFrame, dumlParse(bad, sizeof(bad), f));
}

void a_frame_declaring_more_than_arrived_is_no_frame()
{
    DumlFrame f;
    TEST_ASSERT_EQUAL(DumlParseResult::NoFrame, dumlParse(kRecordStart, 12, f));
    TEST_ASSERT_EQUAL(DumlParseResult::NoFrame, dumlParse(kRecordStart, 0, f));
}

void trailing_bytes_after_a_frame_do_not_break_its_crc()
{
    uint8_t padded[sizeof(kRecordStart) + 4];
    memcpy(padded, kRecordStart, sizeof(kRecordStart));
    memset(padded + sizeof(kRecordStart), 0xAB, 4);

    DumlFrame f;
    TEST_ASSERT_EQUAL(DumlParseResult::ValidFrame, dumlParse(padded, sizeof(padded), f));
    TEST_ASSERT_EQUAL_UINT16(1, f.payloadLen);
    TEST_ASSERT_EQUAL_UINT16(sizeof(kRecordStart), f.frameLen);
}

void the_response_bit_separates_answers_from_requests()
{
    TEST_ASSERT_TRUE(dumlIsResponse(kDumlResponse));
    TEST_ASSERT_FALSE(dumlIsResponse(kDumlRequest));
}

void the_status_frame_carries_the_mode_and_both_capacities()
{
    uint16_t photos = 0, secs = 0;
    uint8_t mode = 0;

    TEST_ASSERT_TRUE(dumlCamStatusRemainingVideoSeconds(kCamStatusCounted,
                                                        sizeof(kCamStatusCounted), secs));
    TEST_ASSERT_EQUAL_UINT16_MESSAGE(0, secs, "the unit that does not belong to Photo");
    TEST_ASSERT_TRUE(dumlCamStatusMode(kCamStatusCounted,
                                       sizeof(kCamStatusCounted), mode));
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x05, mode, "Photo, in cam_status's own vocabulary");

    TEST_ASSERT_TRUE(dumlCamStatusRemainingPhotos(kCamStatusVideo,
                                                  sizeof(kCamStatusVideo), photos));
    TEST_ASSERT_EQUAL_UINT16_MESSAGE(0, photos, "the unit that does not belong to Video");
    TEST_ASSERT_TRUE(dumlCamStatusRemainingVideoSeconds(kCamStatusVideo,
                                                        sizeof(kCamStatusVideo), secs));
    TEST_ASSERT_EQUAL_UINT16_MESSAGE(3475, secs, "Mimo displayed 58MIN");
    TEST_ASSERT_TRUE(dumlCamStatusMode(kCamStatusVideo, sizeof(kCamStatusVideo), mode));
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x01, mode, "Video");
}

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

void the_status_frame_free_space_agrees_with_cam_storage()
{
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(49152, le32(kCamStatusCounted + 9),
                                     "cam_storage's cameraFreeMib, same run");
}

void an_unsent_mode_code_is_refused()
{
    uint8_t buf[32];
    uint16_t n = 0;
    TEST_ASSERT_FALSE(dumlBuildSetMode(0x00, 1, buf, sizeof(buf), n));
    TEST_ASSERT_FALSE(dumlBuildSetMode(0x02, 1, buf, sizeof(buf), n));
    TEST_ASSERT_FALSE(dumlBuildSetMode(0x28, 1, buf, sizeof(buf), n));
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

void the_session_frames_are_the_bytes_that_opened_every_session()
{
    uint8_t buf[64];
    uint16_t n = 0;

    bool ok = dumlBuildSessionOpen(1, buf, sizeof(buf), n);
    expectFrame(ok, buf, n, kSessionOpen, sizeof(kSessionOpen));

    ok = dumlBuildSetPairingPin("triklet-test-client", "osmo", 1, buf, sizeof(buf), n);
    expectFrame(ok, buf, n, kPairingPinSeq1, sizeof(kPairingPinSeq1));
    ok = dumlBuildSetPairingPin("triklet-test-client", "osmo", 4, buf, sizeof(buf), n);
    expectFrame(ok, buf, n, kPairingPinSeq4, sizeof(kPairingPinSeq4));

    ok = dumlBuildPairingApproval(2, buf, sizeof(buf), n);
    expectFrame(ok, buf, n, kApprovalSeq2, sizeof(kApprovalSeq2));
}

void a_pairing_pin_that_does_not_fit_is_refused_without_writing()
{
    uint8_t buf[64];
    uint16_t n = 0xFFFF;
    memset(buf, 0x5A, sizeof(buf));

    char longId[240];
    memset(longId, 'x', sizeof(longId) - 1);
    longId[sizeof(longId) - 1] = '\0';
    TEST_ASSERT_FALSE(dumlBuildSetPairingPin(longId, "0123456789abcdef", 1, buf, sizeof(buf), n));
    TEST_ASSERT_EACH_EQUAL_UINT8(0x5A, buf, sizeof(buf));

    TEST_ASSERT_FALSE(dumlBuildSetPairingPin("triklet-test-client", "osmo", 1, buf, 37, n));
    TEST_ASSERT_EACH_EQUAL_UINT8(0x5A, buf, sizeof(buf));
    TEST_ASSERT_EQUAL_UINT16(0xFFFF, n);
}

void the_pairing_status_claims_only_the_two_codes_seen()
{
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

    const uint8_t yes[] = {0x01}, no[] = {0x00};
    TEST_ASSERT_TRUE(dumlPairingApproved(yes, sizeof yes));
    TEST_ASSERT_FALSE(dumlPairingApproved(no, sizeof no));
    TEST_ASSERT_FALSE(dumlPairingApproved(yes, 0));
    TEST_ASSERT_FALSE(dumlPairingApproved(nullptr, 1));
}

void the_parameter_frame_layout_holds_on_captured_frames()
{
    DumlParam p;

    TEST_ASSERT_TRUE(dumlParseParam(kParamCamStatusVideo, sizeof(kParamCamStatusVideo), p));
    TEST_ASSERT_TRUE(dumlParamNameIs(p, "cam_status"));
    TEST_ASSERT_EQUAL_UINT16(10, p.nameLen);
    TEST_ASSERT_EQUAL_UINT16(9, p.valueLen);

    TEST_ASSERT_TRUE(dumlParseParam(kParamLongName, sizeof(kParamLongName), p));
    TEST_ASSERT_TRUE(dumlParamNameIs(p, "camcap_photo_time_limited_burst_param"));
    TEST_ASSERT_EQUAL_UINT16(37, p.nameLen);
    TEST_ASSERT_EQUAL_UINT16(29, p.valueLen);
    TEST_ASSERT_FALSE(dumlParamNameIs(p, "cam_status"));
}

void a_parameter_frame_failing_either_invariant_is_refused()
{
    TEST_ASSERT_FALSE(paramParsesWithByte(11, kParamCamStatusVideo[11] + 1));
    TEST_ASSERT_FALSE(paramParsesWithByte(31, kParamCamStatusVideo[31] + 1));
    TEST_ASSERT_FALSE(paramParsesWithByte(1, 0x07));
}

void cam_status_byte_4_is_the_mode_and_byte_3_leads_it_by_one_frame()
{
    struct Row
    {
        const uint8_t *frame;
        size_t len;
        uint8_t mode;
        uint8_t subState;
    };
    static const Row kRows[] = {
        {kParamCamStatusVideo, sizeof(kParamCamStatusVideo), kDumlModeVideo, 1},
        {kParamCamStatusLagging, sizeof(kParamCamStatusLagging), kDumlModeVideo, 0},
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
    DumlParam p;
    DumlCamStorage s;
    TEST_ASSERT_TRUE(dumlParseParam(kParamCamStorage, sizeof(kParamCamStorage), p));
    TEST_ASSERT_TRUE(dumlParamCamStorage(p, s));
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(49152, s.cameraFreeMib, "the screen read 48.0G");
    TEST_ASSERT_EQUAL_UINT16_MESSAGE(3484, s.videoSeconds, "the screen read 58MIN");

    TEST_ASSERT_EQUAL_UINT32(40656, s.remainingPhotos);

    TEST_ASSERT_EQUAL_UINT32(48, s.cameraFreeMib / 1024);
    TEST_ASSERT_EQUAL_UINT32(58, s.videoSeconds / 60);
}

void the_photo_count_is_anchored_and_appears_in_both_frames()
{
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

    TEST_ASSERT_EQUAL_UINT32(s.remainingPhotos, (uint32_t)photos);
}

void the_dock_store_is_never_what_the_camera_reports()
{
    DumlParam p;
    p.index = 0;
    p.name = "cam_storage";
    p.nameLen = 11;
    p.value = kCamStorageValueCounted;
    p.valueLen = (uint16_t)sizeof(kCamStorageValueCounted);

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
    uint8_t shortened[sizeof(kParamCamStorage) - 3];
    DumlParam p;
    DumlCamStorage s;
    memcpy(shortened, kParamCamStorage, sizeof(shortened));
    shortened[11] = (uint8_t)(shortened[11] - 3);
    shortened[32] = (uint8_t)(shortened[32] - 3);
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

void the_recording_bit_and_the_elapsed_counter()
{
    bool rec = true;
    uint16_t sec = 0xFFFF;

    TEST_ASSERT_TRUE(dumlCamStatusRecording(kStatusIdle, sizeof(kStatusIdle), rec));
    TEST_ASSERT_FALSE(rec);
    TEST_ASSERT_TRUE(dumlCamStatusElapsed(kStatusIdle, sizeof(kStatusIdle), sec));
    TEST_ASSERT_EQUAL_UINT16(0, sec);

    uint8_t recording[sizeof(kStatusIdle)];
    memcpy(recording, kStatusIdle, sizeof(recording));
    recording[0] = kDumlStateRecording;
    recording[29] = 0x0B;
    recording[30] = 0x00;
    TEST_ASSERT_TRUE(dumlCamStatusRecording(recording, sizeof(recording), rec));
    TEST_ASSERT_TRUE(rec);
    TEST_ASSERT_TRUE(dumlCamStatusElapsed(recording, sizeof(recording), sec));
    TEST_ASSERT_EQUAL_UINT16(11, sec);

    bool fin = false;
    TEST_ASSERT_TRUE(dumlCamStatusFinalising(recording, sizeof(recording), fin));
    TEST_ASSERT_FALSE(fin);

    recording[0] = kDumlStateFinalising;
    TEST_ASSERT_TRUE(dumlCamStatusRecording(recording, sizeof(recording), rec));
    TEST_ASSERT_TRUE(rec);
    TEST_ASSERT_TRUE(dumlCamStatusFinalising(recording, sizeof(recording), fin));
    TEST_ASSERT_TRUE(fin);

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
    TEST_ASSERT_EQUAL_UINT8(74, pc);
}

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

void the_pairing_identifier_is_derived_from_the_boards_address()
{
    const uint8_t board[6] = {0xbb, 0xb0, 0xa5, 0x85, 0x29, 0x88};
    char id[kDumlIdentifierChars + 1];

    TEST_ASSERT_TRUE(dumlBridgeIdentifier(board, id, sizeof(id)));
    TEST_ASSERT_EQUAL_STRING("triklet-882985A5B0BB", id);
    TEST_ASSERT_EQUAL_UINT32(kDumlIdentifierChars, strlen(id));

    char again[kDumlIdentifierChars + 1];
    TEST_ASSERT_TRUE(dumlBridgeIdentifier(board, again, sizeof(again)));
    TEST_ASSERT_EQUAL_STRING(id, again);

    const uint8_t other[6] = {0xba, 0xb0, 0xa5, 0x85, 0x29, 0x88};
    TEST_ASSERT_TRUE(dumlBridgeIdentifier(other, again, sizeof(again)));
    TEST_ASSERT_EQUAL_STRING("triklet-882985A5B0BA", again);

    char small[kDumlIdentifierChars] = {0};
    TEST_ASSERT_FALSE(dumlBridgeIdentifier(board, small, sizeof(small)));
    TEST_ASSERT_EQUAL_UINT32(0, strlen(small));
    TEST_ASSERT_FALSE(dumlBridgeIdentifier(nullptr, id, sizeof(id)));
}

void a_derived_identifier_fits_the_pairing_frame()
{
    const uint8_t board[6] = {0xbb, 0xb0, 0xa5, 0x85, 0x29, 0x88};
    char id[kDumlIdentifierChars + 1];
    TEST_ASSERT_TRUE(dumlBridgeIdentifier(board, id, sizeof(id)));

    uint8_t frame[64];
    uint16_t n = 0;
    TEST_ASSERT_TRUE(dumlBuildSetPairingPin(id, "osmo", 1, frame, sizeof(frame), n));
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

    TEST_ASSERT_FALSE(dumlAdvertisedAwake(other, sizeof(other), up));
    TEST_ASSERT_FALSE(dumlAdvertisedAwake(nullptr, 0, up));
}

void the_sub_mode_setter_is_the_bytes_that_set_the_camera_both_ways()
{
    uint8_t buf[32];
    uint16_t n = 0;
    bool ok = dumlBuildPhotoSubMode(true, 8, buf, sizeof(buf), n);
    expectFrame(ok, buf, n, kSubModeBurst, sizeof(kSubModeBurst));
    ok = dumlBuildPhotoSubMode(false, 10, buf, sizeof(buf), n);
    expectFrame(ok, buf, n, kSubModeSingle, sizeof(kSubModeSingle));

    TEST_ASSERT_EQUAL_UINT32(3000, kDumlBurstDurationMs);
    TEST_ASSERT_EQUAL_UINT8(9, kDumlBurstCount);
}

void photo_state_reads_single_and_multiple_from_byte_zero()
{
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
    TEST_ASSERT_EQUAL(CameraMode::Other, dumlModeToCameraMode(0x00, DumlPhotoSubMode::Burst));
    TEST_ASSERT_EQUAL(CameraMode::Other, dumlModeToCameraMode(0x02, DumlPhotoSubMode::Unknown));
    TEST_ASSERT_EQUAL(CameraMode::Other, dumlModeToCameraMode(0x28, DumlPhotoSubMode::Single));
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
