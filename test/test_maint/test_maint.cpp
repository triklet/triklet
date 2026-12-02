// The maintenance protocol on the
// MSP wire. Framing is rejected on each of the five fields alone with no side
// effect, a frame inside an MSP payload is payload, and the closed verb list
// is the product's three. The native_bench env builds this suite again with
// CB_MAINT_BENCH, where REBOOT and BOOT_OTHER reply and then restart.

#include <string.h>
#include <unity.h>

#include "Maintenance.h"
#include "MspClient.h"
#include "MspWire.h"
#include "msp_ids.h"

void setUp()
{
    mspWire = MspWire();
}
void tearDown() {}

namespace
{

struct FakeHandler;

// The handler built last, which the maintenance functions answer from.
FakeHandler *gHandler = nullptr;

struct FakeHandler
{
    const char *name = "unit";
    MaintHealth health = {6, 0x0123, 0x0045}; // a task watchdog reset
    uint8_t setupStatus = kMaintOk;
    int setupCalls = 0;
#if defined(CB_MAINT_BENCH)
    uint8_t otherStatus = kMaintOk;
    int otherCalls = 0;
    uint8_t seedReason = 0;
    int seedCalls = 0;
    int corruptCalls = 0;
    int unreachableCalls = 0;
    uint8_t verifyBytes[4] = {1, 0, 2, 2};
    int verifyCalls = 0;
    uint8_t bleBytes[3] = {(uint8_t)(int8_t)-12, (uint8_t)(int8_t)-12, 0};
    int bleCalls = 0;
    uint8_t apBytes[2] = {20, 0};
    int apCalls = 0;
    uint8_t cpuBytes[3] = {80, 80, 160};
    int cpuCalls = 0;
    uint8_t loopBytes[4] = {0xE8, 0x03, 2, 0}; // 1000 passes, 2 ms
    int loopCalls = 0;
    uint8_t bondBytes[6] = {1, 1, 0, 1, 0x0C, 0x02}; // one bond left; one removal done under a scan, the list refused
    int bondCalls = 0;
    uint8_t cameraStatus = kMaintOk;
    int cameraCalls = 0;
    uint8_t cameraTarget = 0xEE;
    uint8_t stateBytes[5] = {14, 2, 4, 0, 0}; // HERO11, held, idle in Video
    int stateCalls = 0;
#endif
    int restarts = 0;
    uint16_t outLenAtRestart = 0xFFFF;

    FakeHandler() { gHandler = this; }

    uint8_t info(uint8_t *out, uint8_t cap)
    {
        uint8_t n = 0;
        while (name[n] && n < cap)
        {
            out[n] = (uint8_t)name[n];
            n++;
        }
        return n;
    }
    uint8_t requestSetup()
    {
        setupCalls++;
        return setupStatus;
    }
#if defined(CB_MAINT_BENCH)
    uint8_t prepareBootOther()
    {
        otherCalls++;
        return otherStatus;
    }
    uint8_t seedNvs()
    {
        seedCalls++;
        return seedReason;
    }
    uint8_t corruptNvs()
    {
        corruptCalls++;
        return seedReason;
    }
    uint8_t unreachableNvs()
    {
        unreachableCalls++;
        return seedReason;
    }
    uint8_t verifyNvs(uint8_t *out, uint8_t cap)
    {
        verifyCalls++;
        const uint8_t n = (uint8_t)(sizeof verifyBytes < cap ? sizeof verifyBytes : cap);
        for (uint8_t i = 0; i < n; i++)
            out[i] = verifyBytes[i];
        return n;
    }
    uint8_t bleTxPower(uint8_t *out, uint8_t cap)
    {
        bleCalls++;
        return copyOut(bleBytes, sizeof bleBytes, out, cap);
    }
    uint8_t apBandwidth(uint8_t *out, uint8_t cap)
    {
        apCalls++;
        return copyOut(apBytes, sizeof apBytes, out, cap);
    }
    uint8_t cpuClock(uint8_t *out, uint8_t cap)
    {
        cpuCalls++;
        return copyOut(cpuBytes, sizeof cpuBytes, out, cap);
    }
    uint8_t loopStats(uint8_t *out, uint8_t cap)
    {
        loopCalls++;
        return copyOut(loopBytes, sizeof loopBytes, out, cap);
    }
    uint8_t bondStore(uint8_t *out, uint8_t cap)
    {
        bondCalls++;
        return copyOut(bondBytes, sizeof bondBytes, out, cap);
    }
    uint8_t cameraCommand(uint8_t target)
    {
        cameraCalls++;
        cameraTarget = target;
        return cameraStatus;
    }
    uint8_t cameraState(uint8_t *out, uint8_t cap)
    {
        stateCalls++;
        return copyOut(stateBytes, sizeof stateBytes, out, cap);
    }
    static uint8_t copyOut(const uint8_t *src, size_t len, uint8_t *out, uint8_t cap)
    {
        const uint8_t n = (uint8_t)(len < cap ? len : cap);
        for (uint8_t i = 0; i < n; i++)
            out[i] = src[i];
        return n;
    }
#endif
    void restart()
    {
        restarts++;
        outLenAtRestart = mspWire.outLen;
    }
};

struct Rig
{
    FakeHandler handler;
    MaintenanceProtocol proto;

    void feed(const uint8_t *data, size_t len)
    {
        for (size_t i = 0; i < len; i++)
            proto.feed(data[i]);
    }
};

uint8_t request(uint8_t verb, uint8_t *out)
{
    return maintEncode(verb, nullptr, 0, out, kMaintFrameMax);
}

void expectReply(uint8_t verb, const uint8_t *payload, uint8_t len)
{
    uint8_t want[kMaintFrameMax];
    const uint8_t n = maintEncode((uint8_t)(verb | kMaintReplyBit), payload, len, want, sizeof(want));
    TEST_ASSERT_EQUAL_UINT16(n, mspWire.outLen);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(want, mspWire.out, n);
}

void expectNothingHappened(const Rig &r)
{
    TEST_ASSERT_EQUAL_UINT16(0, mspWire.outLen);
    TEST_ASSERT_EQUAL_INT(0, r.handler.setupCalls);
    TEST_ASSERT_EQUAL_INT(0, r.handler.restarts);
    TEST_ASSERT_EQUAL_UINT32(0, r.proto.accepted());
}

// A v2-native reply from the FC, the shape MspDecoder accepts.
uint8_t v2Reply(uint16_t cmd, const uint8_t *payload, uint8_t len, uint8_t *out)
{
    uint8_t n = 0;
    out[n++] = '$';
    out[n++] = 'X';
    out[n++] = '>';
    const uint8_t body = n;
    out[n++] = 0;
    out[n++] = (uint8_t)(cmd & 0xFF);
    out[n++] = (uint8_t)(cmd >> 8);
    out[n++] = len;
    out[n++] = 0;
    for (uint8_t i = 0; i < len; i++)
        out[n++] = payload[i];
    out[n] = mspCrc8DvbS2Update(0, out + body, (uint16_t)(n - body));
    return (uint8_t)(n + 1);
}

} // namespace

// Maintenance's actions (Maintenance.h), on the handler built last.
MaintHealth maintHealth()
{
    return gHandler->health;
}

uint8_t maintInfo(uint8_t *out, uint8_t cap)
{
    return gHandler->info(out, cap);
}

uint8_t maintRequestSetup()
{
    return gHandler->requestSetup();
}

#if defined(CB_MAINT_BENCH)
uint8_t maintPrepareBootOther()
{
    return gHandler->prepareBootOther();
}

uint8_t maintSeedNvs()
{
    return gHandler->seedNvs();
}

uint8_t maintCorruptNvs()
{
    return gHandler->corruptNvs();
}

uint8_t maintUnreachableNvs()
{
    return gHandler->unreachableNvs();
}

uint8_t maintVerifyNvs(uint8_t *out, uint8_t cap)
{
    return gHandler->verifyNvs(out, cap);
}

uint8_t maintBleTxPower(uint8_t *out, uint8_t cap)
{
    return gHandler->bleTxPower(out, cap);
}

uint8_t maintApBandwidth(uint8_t *out, uint8_t cap)
{
    return gHandler->apBandwidth(out, cap);
}

uint8_t maintCpuClock(uint8_t *out, uint8_t cap)
{
    return gHandler->cpuClock(out, cap);
}

uint8_t maintLoopStats(uint8_t *out, uint8_t cap)
{
    return gHandler->loopStats(out, cap);
}

uint8_t maintBondStore(uint8_t *out, uint8_t cap)
{
    return gHandler->bondStore(out, cap);
}

uint8_t maintCameraCommand(uint8_t target)
{
    return gHandler->cameraCommand(target);
}

uint8_t maintCameraState(uint8_t *out, uint8_t cap)
{
    return gHandler->cameraState(out, cap);
}
#endif

void maintRestart()
{
    gHandler->restart();
}

// ---- the three verbs -----------------------------------------------------

void a_ping_is_answered_with_an_empty_reply()
{
    Rig r;
    uint8_t f[kMaintFrameMax];
    r.feed(f, request((uint8_t)MaintVerb::Ping, f));

    TEST_ASSERT_EQUAL_UINT32(1, r.proto.accepted());
    expectReply((uint8_t)MaintVerb::Ping, nullptr, 0);
    TEST_ASSERT_EQUAL_INT(0, r.handler.restarts);
}

void get_info_carries_version_flags_health_and_the_image_name()
{
    Rig r;
    uint8_t f[kMaintFrameMax];
    r.feed(f, request((uint8_t)MaintVerb::GetInfo, f));

    // The bench flag is set exactly when the bench verbs are compiled in.
#if defined(CB_MAINT_BENCH)
    TEST_ASSERT_EQUAL_HEX8(kMaintInfoFlagBench | kMaintInfoFlagHealth, kMaintInfoFlags);
#else
    TEST_ASSERT_EQUAL_HEX8(kMaintInfoFlagHealth, kMaintInfoFlags);
#endif
    const uint8_t want[] = {kMaintVersion, kMaintInfoFlags, 6, 0x23, 0x01, 0x45, 0x00, 'u', 'n', 'i', 't'};
    expectReply((uint8_t)MaintVerb::GetInfo, want, sizeof(want));
}

void get_info_truncates_a_long_name_to_the_payload()
{
    Rig r;
    r.handler.name = "a-name-much-longer-than-the-thirty-two-bytes-a-payload-holds";
    uint8_t f[kMaintFrameMax];
    r.feed(f, request((uint8_t)MaintVerb::GetInfo, f));

    TEST_ASSERT_EQUAL_UINT32(1, r.proto.accepted());
    TEST_ASSERT_EQUAL_UINT16(kMaintHeaderLen + kMaintMaxPayload + 1, mspWire.outLen);
    TEST_ASSERT_EQUAL_UINT8(kMaintMaxPayload, mspWire.out[5]);
}

void boot_setup_replies_with_the_handler_status_and_never_restarts()
{
    // BOOT_SETUP is a Setup request, answered before validation.
    // SETUP is entered live from RUN, so nothing restarts, whatever
    // the handler answers.
    const uint8_t statuses[] = {kMaintOk, kMaintLate};
    for (uint8_t status : statuses)
    {
        mspWire = MspWire();
        Rig r;
        r.handler.setupStatus = status;
        uint8_t f[kMaintFrameMax];
        r.feed(f, request((uint8_t)MaintVerb::BootSetup, f));

        TEST_ASSERT_EQUAL_INT(1, r.handler.setupCalls);
        expectReply((uint8_t)MaintVerb::BootSetup, &status, 1);
        TEST_ASSERT_EQUAL_INT(0, r.handler.restarts);
    }
}

void a_reply_the_port_refuses_is_counted_and_the_action_still_happens()
{
    Rig r;
    mspWire.refuse = true;
    uint8_t f[kMaintFrameMax];
    r.feed(f, request((uint8_t)MaintVerb::BootSetup, f));

    TEST_ASSERT_EQUAL_UINT32(1, r.proto.unsent());
    TEST_ASSERT_EQUAL_INT(1, r.handler.setupCalls);
    TEST_ASSERT_EQUAL_INT(0, r.handler.restarts);
}

void two_frames_back_to_back_are_two_replies()
{
    Rig r;
    uint8_t f[kMaintFrameMax];
    const uint8_t n = request((uint8_t)MaintVerb::Ping, f);
    r.feed(f, n);
    r.feed(f, n);

    TEST_ASSERT_EQUAL_UINT32(2, r.proto.accepted());
    TEST_ASSERT_EQUAL_UINT16(2 * n, mspWire.outLen);
}

// ---- framing: each of the five fields rejects alone --------

void a_wrong_version_is_discarded_with_no_side_effect()
{
    Rig r;
    uint8_t f[kMaintFrameMax];
    const uint8_t n = request((uint8_t)MaintVerb::BootSetup, f);
    f[4] = kMaintVersion + 1;
    f[n - 1] = mspCrc8DvbS2Update(0, f, (uint16_t)(n - 1)); // integrity holds; only the version is wrong
    r.feed(f, n);

    expectNothingHappened(r);
    TEST_ASSERT_EQUAL_UINT32(1, r.proto.rejected());
    TEST_ASSERT_EQUAL(MaintenanceProtocol::Reject::Version, r.proto.lastReject());
}

void a_length_past_the_payload_bound_is_discarded()
{
    Rig r;
    uint8_t f[kMaintFrameMax];
    const uint8_t n = request((uint8_t)MaintVerb::Ping, f);
    f[5] = kMaintMaxPayload + 1;
    f[n - 1] = mspCrc8DvbS2Update(0, f, (uint16_t)(n - 1));
    r.feed(f, n);

    expectNothingHappened(r);
    TEST_ASSERT_EQUAL(MaintenanceProtocol::Reject::Length, r.proto.lastReject());
}

void a_length_the_verb_does_not_take_is_discarded()
{
    // A PING with one payload byte, correctly checksummed. The frame is
    // well-formed and still not a PING.
    Rig r;
    const uint8_t extra = 0x00;
    uint8_t f[kMaintFrameMax];
    const uint8_t n = maintEncode((uint8_t)MaintVerb::Ping, &extra, 1, f, sizeof(f));
    r.feed(f, n);

    expectNothingHappened(r);
    TEST_ASSERT_EQUAL(MaintenanceProtocol::Reject::Length, r.proto.lastReject());
}

void an_unknown_verb_is_discarded_and_the_bench_verbs_are_unknown_to_the_product()
{
    // 0x04 and 0x40 are the bench image's REBOOT and BOOT_OTHER; the product's
    // verb list (PING, GET_INFO, BOOT_SETUP) does not have them.
    const uint8_t strangers[] = {
        0x00,
        0x05,
        0x7F,
#if !defined(CB_MAINT_BENCH)
        0x04,
        0x40,
        0x41,
        0x42,
        0x43,
        0x44,
        0x45,
        0x46,
        0x4A,
        0x4B,
#endif
    };
    for (size_t i = 0; i < sizeof(strangers); i++)
    {
        Rig r;
        uint8_t f[kMaintFrameMax];
        r.feed(f, request(strangers[i], f));

        expectNothingHappened(r);
        TEST_ASSERT_EQUAL(MaintenanceProtocol::Reject::Verb, r.proto.lastReject());
    }
}

void a_reply_is_not_a_request()
{
    Rig r;
    uint8_t f[kMaintFrameMax];
    r.feed(f, request((uint8_t)((uint8_t)MaintVerb::BootSetup | kMaintReplyBit), f));

    expectNothingHappened(r);
    TEST_ASSERT_EQUAL(MaintenanceProtocol::Reject::Verb, r.proto.lastReject());
}

void a_bad_integrity_check_is_discarded()
{
    Rig r;
    uint8_t f[kMaintFrameMax];
    const uint8_t n = request((uint8_t)MaintVerb::BootSetup, f);
    f[n - 1] ^= 0x01;
    r.feed(f, n);

    expectNothingHappened(r);
    TEST_ASSERT_EQUAL(MaintenanceProtocol::Reject::Crc, r.proto.lastReject());
}

void a_wrong_magic_byte_opens_nothing_and_the_next_frame_still_lands()
{
    Rig r;
    uint8_t f[kMaintFrameMax];
    const uint8_t n = request((uint8_t)MaintVerb::Ping, f);

    uint8_t bad[kMaintFrameMax];
    memcpy(bad, f, n);
    bad[2] = 'X';
    r.feed(bad, n);
    TEST_ASSERT_EQUAL_UINT32(0, r.proto.accepted());
    TEST_ASSERT_EQUAL_UINT32(0, r.proto.rejected());
    TEST_ASSERT_TRUE(r.proto.noise() > 0);

    // Lead byte twice: the second one is the frame's, and the first is noise.
    const uint8_t lead = kMaintMagic[0];
    r.proto.feed(lead);
    r.feed(f, n);
    TEST_ASSERT_EQUAL_UINT32(1, r.proto.accepted());
}

// ---- sharing the wire with MSP ---------------------------------------------

void a_maintenance_frame_inside_an_msp_payload_is_payload()
{
    FakeHandler handler;
    MaintenanceProtocol proto;
    MspClient client(1000);
    client.setOutOfFrameSink(&proto);

    // A byte-for-byte BOOT_SETUP frame, carried as MSP_STATUS's reply payload.
    uint8_t inner[kMaintFrameMax];
    const uint8_t innerLen = request((uint8_t)MaintVerb::BootSetup, inner);
    uint8_t wire[64];
    const uint8_t wireLen = v2Reply(MSP_STATUS, inner, innerLen, wire);

    TEST_ASSERT_TRUE(client.request(MSP_STATUS, 0));
    mspWire.push(wire, wireLen);
    client.update(1);

    const MspClient::Reply reply = client.take();
    TEST_ASSERT_EQUAL(MspClient::Outcome::Answered, reply.outcome);
    TEST_ASSERT_EQUAL_UINT8(innerLen, reply.len);

    TEST_ASSERT_EQUAL_UINT32(0, proto.accepted());
    TEST_ASSERT_EQUAL_UINT32(0, proto.noise());
    TEST_ASSERT_EQUAL_INT(0, handler.setupCalls);
    TEST_ASSERT_EQUAL_INT(0, handler.restarts);
}

void bytes_no_msp_frame_claims_reach_the_protocol_and_frames_do_not()
{
    FakeHandler handler;
    MaintenanceProtocol proto;
    MspClient client(1000);
    client.setOutOfFrameSink(&proto);

    uint8_t ping[kMaintFrameMax];
    const uint8_t pingLen = request((uint8_t)MaintVerb::Ping, ping);
    const uint8_t status[3] = {1, 2, 3};
    uint8_t wire[64];
    const uint8_t wireLen = v2Reply(MSP_STATUS, status, 3, wire);

    TEST_ASSERT_TRUE(client.request(MSP_STATUS, 0));
    mspWire.push(ping, pingLen);
    mspWire.push(wire, wireLen);
    mspWire.push(ping, pingLen);
    client.update(1);
    client.update(1);
    client.update(1);

    TEST_ASSERT_EQUAL(MspClient::Outcome::Answered, client.take().outcome);
    TEST_ASSERT_EQUAL_UINT32(2, proto.accepted());
    TEST_ASSERT_EQUAL_UINT32(0, client.decoder().discarded());
}

void without_a_sink_the_same_bytes_are_msp_discards()
{
    MspClient client(1000);

    uint8_t ping[kMaintFrameMax];
    const uint8_t pingLen = request((uint8_t)MaintVerb::Ping, ping);
    mspWire.push(ping, pingLen);
    client.update(1);

    TEST_ASSERT_EQUAL_UINT32(pingLen, client.decoder().discarded());
}

void a_stray_dollar_costs_the_frame_behind_it_and_no_more()
{
    // '$' opens an MSP frame and the next byte closes it as not-v2; that byte
    // was the magic's lead and is gone. The frame after is intact.
    FakeHandler handler;
    MaintenanceProtocol proto;
    MspClient client(1000);
    client.setOutOfFrameSink(&proto);

    uint8_t ping[kMaintFrameMax];
    const uint8_t pingLen = request((uint8_t)MaintVerb::Ping, ping);
    const uint8_t dollar = '$';
    mspWire.push(&dollar, 1);
    mspWire.push(ping, pingLen);
    mspWire.push(ping, pingLen);
    client.update(1);

    TEST_ASSERT_EQUAL_UINT32(1, proto.accepted());
}

#if defined(CB_MAINT_BENCH)
// ---- the bench verbs (native_bench) --------------------------------------

void reboot_replies_and_then_restarts()
{
    Rig r;
    uint8_t f[kMaintFrameMax];
    r.feed(f, request((uint8_t)MaintVerb::Reboot, f));

    expectReply((uint8_t)MaintVerb::Reboot, nullptr, 0);
    TEST_ASSERT_EQUAL_INT(1, r.handler.restarts);
    // The acknowledgement was on the wire before the restart was asked for.
    TEST_ASSERT_EQUAL_UINT16(mspWire.outLen, r.handler.outLenAtRestart);
}

void a_refused_reboot_reply_still_restarts()
{
    Rig r;
    mspWire.refuse = true;
    uint8_t f[kMaintFrameMax];
    r.feed(f, request((uint8_t)MaintVerb::Reboot, f));

    TEST_ASSERT_EQUAL_UINT32(1, r.proto.unsent());
    TEST_ASSERT_EQUAL_INT(1, r.handler.restarts);
}

void a_corrupt_reboot_frame_does_not_restart()
{
    Rig r;
    uint8_t f[kMaintFrameMax];
    const uint8_t n = request((uint8_t)MaintVerb::Reboot, f);
    f[n - 1] ^= 0x01;
    r.feed(f, n);

    expectNothingHappened(r);
    TEST_ASSERT_EQUAL(MaintenanceProtocol::Reject::Crc, r.proto.lastReject());
}

void nvs_seed_replies_its_reason_and_never_restarts()
{
    // The power cycle after a seed is the OPERATOR's, and it is the state under
    // test; a restart from here would replace it with one this image chose.
    const uint8_t reasons[] = {0, 2};
    for (uint8_t reason : reasons)
    {
        mspWire = MspWire();
        Rig r;
        r.handler.seedReason = reason;
        uint8_t f[kMaintFrameMax];
        r.feed(f, request((uint8_t)MaintVerb::NvsSeed, f));

        TEST_ASSERT_EQUAL_INT(1, r.handler.seedCalls);
        expectReply((uint8_t)MaintVerb::NvsSeed, &reason, 1);
        TEST_ASSERT_EQUAL_INT(0, r.handler.restarts);
    }
}

void the_two_stored_state_verbs_reply_a_reason_and_never_restart()
{
    // As the seed: what follows is a flash of the product image and a start on
    // what was left, and neither is this image's to make.
    const uint8_t reasons[] = {0, 11};
    for (uint8_t reason : reasons)
    {
        mspWire = MspWire();
        Rig r;
        r.handler.seedReason = reason;
        uint8_t f[kMaintFrameMax];
        r.feed(f, request((uint8_t)MaintVerb::NvsCorrupt, f));
        TEST_ASSERT_EQUAL_INT(1, r.handler.corruptCalls);
        TEST_ASSERT_EQUAL_INT(0, r.handler.unreachableCalls);
        expectReply((uint8_t)MaintVerb::NvsCorrupt, &reason, 1);

        mspWire = MspWire();
        Rig q;
        q.handler.seedReason = reason;
        q.feed(f, request((uint8_t)MaintVerb::NvsUnreachable, f));
        TEST_ASSERT_EQUAL_INT(1, q.handler.unreachableCalls);
        TEST_ASSERT_EQUAL_INT(0, q.handler.corruptCalls);
        expectReply((uint8_t)MaintVerb::NvsUnreachable, &reason, 1);

        TEST_ASSERT_EQUAL_INT(0, r.handler.seedCalls + q.handler.seedCalls);
        TEST_ASSERT_EQUAL_INT(0, r.handler.restarts + q.handler.restarts);
    }
}

void nvs_verify_carries_the_handler_bytes_and_never_restarts()
{
    Rig r;
    uint8_t f[kMaintFrameMax];
    r.feed(f, request((uint8_t)MaintVerb::NvsVerify, f));

    TEST_ASSERT_EQUAL_INT(1, r.handler.verifyCalls);
    const uint8_t want[4] = {1, 0, 2, 2};
    expectReply((uint8_t)MaintVerb::NvsVerify, want, 4);
    TEST_ASSERT_EQUAL_INT(0, r.handler.restarts);
}

// The read-backs of the BLE transmit power and of the Setup AP's 20 MHz
// bandwidth. Both carry the handler's line through unchanged, and a read-back
// that changes the device is the one thing they must never be.
void the_radio_read_backs_carry_their_line_and_never_restart()
{
    Rig r;
    uint8_t f[kMaintFrameMax];
    r.feed(f, request((uint8_t)MaintVerb::BleTxPower, f));
    TEST_ASSERT_EQUAL_INT(1, r.handler.bleCalls);
    expectReply((uint8_t)MaintVerb::BleTxPower, r.handler.bleBytes, 3);
    TEST_ASSERT_EQUAL_INT(0, r.handler.restarts);

    mspWire = MspWire();
    Rig s;
    s.feed(f, request((uint8_t)MaintVerb::ApBandwidth, f));
    TEST_ASSERT_EQUAL_INT(1, s.handler.apCalls);
    expectReply((uint8_t)MaintVerb::ApBandwidth, s.handler.apBytes, 2);
    TEST_ASSERT_EQUAL_INT(0, s.handler.restarts);

    // The core's clock reads the same way: three bytes through, no restart.
    mspWire = MspWire();
    Rig c;
    c.feed(f, request((uint8_t)MaintVerb::CpuClock, f));
    TEST_ASSERT_EQUAL_INT(1, c.handler.cpuCalls);
    expectReply((uint8_t)MaintVerb::CpuClock, c.handler.cpuBytes, 3);
    TEST_ASSERT_EQUAL_INT(0, c.handler.restarts);
    // The loop's figures read the same way: four bytes through, no restart.
    mspWire = MspWire();
    Rig l;
    l.feed(f, request((uint8_t)MaintVerb::LoopStats, f));
    TEST_ASSERT_EQUAL_INT(1, l.handler.loopCalls);
    expectReply((uint8_t)MaintVerb::LoopStats, l.handler.loopBytes, 4);
    TEST_ASSERT_EQUAL_INT(0, l.handler.restarts);
    // The bond store's line, both of the removal's codes included: six bytes
    // through, no restart.
    mspWire = MspWire();
    Rig b;
    b.feed(f, request((uint8_t)MaintVerb::BondStore, f));
    TEST_ASSERT_EQUAL_INT(1, b.handler.bondCalls);
    expectReply((uint8_t)MaintVerb::BondStore, b.handler.bondBytes, 6);
    TEST_ASSERT_EQUAL_INT(0, b.handler.restarts);
}

void boot_other_replies_its_status_and_restarts_only_on_ok()
{
    const uint8_t statuses[] = {kMaintOk, kMaintNoOtherSlot, kMaintBadImage};
    for (uint8_t status : statuses)
    {
        mspWire = MspWire();
        Rig r;
        r.handler.otherStatus = status;
        uint8_t f[kMaintFrameMax];
        r.feed(f, request((uint8_t)MaintVerb::BootOther, f));

        TEST_ASSERT_EQUAL_INT(1, r.handler.otherCalls);
        expectReply((uint8_t)MaintVerb::BootOther, &status, 1);
        TEST_ASSERT_EQUAL_INT(status == kMaintOk ? 1 : 0, r.handler.restarts);
    }
}

// The bench camera probe: CAMERA_COMMAND hands its byte to the handler and
// replies its status; CAMERA_STATE carries its five bytes. Neither restarts.
void the_camera_command_carries_its_byte_and_replies_the_status()
{
    const uint8_t statuses[] = {kMaintOk, kMaintRefused, kMaintBadArgument, kMaintNoCamera};
    const uint8_t targets[] = {2, kMaintCameraRecord};
    for (uint8_t target : targets)
    {
        for (uint8_t status : statuses)
        {
            mspWire = MspWire();
            Rig r;
            r.handler.cameraStatus = status;
            uint8_t f[kMaintFrameMax];
            r.feed(f, maintEncode((uint8_t)MaintVerb::CameraCommand, &target, 1, f, sizeof(f)));

            TEST_ASSERT_EQUAL_INT(1, r.handler.cameraCalls);
            TEST_ASSERT_EQUAL_UINT8(target, r.handler.cameraTarget);
            expectReply((uint8_t)MaintVerb::CameraCommand, &status, 1);
            TEST_ASSERT_EQUAL_INT(0, r.handler.restarts);
        }
    }

    mspWire = MspWire();
    Rig s;
    uint8_t f[kMaintFrameMax];
    s.feed(f, request((uint8_t)MaintVerb::CameraState, f));
    TEST_ASSERT_EQUAL_INT(1, s.handler.stateCalls);
    expectReply((uint8_t)MaintVerb::CameraState, s.handler.stateBytes, sizeof s.handler.stateBytes);
    TEST_ASSERT_EQUAL_INT(0, s.handler.restarts);
}

// A command without its byte names nothing to do: discarded, unanswered.
void a_camera_command_without_its_byte_is_discarded()
{
    Rig r;
    uint8_t f[kMaintFrameMax];
    r.feed(f, request((uint8_t)MaintVerb::CameraCommand, f));

    TEST_ASSERT_EQUAL_INT(0, r.handler.cameraCalls);
    expectNothingHappened(r);
    TEST_ASSERT_EQUAL(MaintenanceProtocol::Reject::Length, r.proto.lastReject());
}
#endif

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(a_ping_is_answered_with_an_empty_reply);
    RUN_TEST(get_info_carries_version_flags_health_and_the_image_name);
    RUN_TEST(get_info_truncates_a_long_name_to_the_payload);
    RUN_TEST(boot_setup_replies_with_the_handler_status_and_never_restarts);
    RUN_TEST(a_reply_the_port_refuses_is_counted_and_the_action_still_happens);
    RUN_TEST(two_frames_back_to_back_are_two_replies);
    RUN_TEST(a_wrong_version_is_discarded_with_no_side_effect);
    RUN_TEST(a_length_past_the_payload_bound_is_discarded);
    RUN_TEST(a_length_the_verb_does_not_take_is_discarded);
    RUN_TEST(an_unknown_verb_is_discarded_and_the_bench_verbs_are_unknown_to_the_product);
    RUN_TEST(a_reply_is_not_a_request);
    RUN_TEST(a_bad_integrity_check_is_discarded);
    RUN_TEST(a_wrong_magic_byte_opens_nothing_and_the_next_frame_still_lands);
    RUN_TEST(a_maintenance_frame_inside_an_msp_payload_is_payload);
    RUN_TEST(bytes_no_msp_frame_claims_reach_the_protocol_and_frames_do_not);
    RUN_TEST(without_a_sink_the_same_bytes_are_msp_discards);
    RUN_TEST(a_stray_dollar_costs_the_frame_behind_it_and_no_more);
#if defined(CB_MAINT_BENCH)
    RUN_TEST(reboot_replies_and_then_restarts);
    RUN_TEST(a_refused_reboot_reply_still_restarts);
    RUN_TEST(a_corrupt_reboot_frame_does_not_restart);
    RUN_TEST(boot_other_replies_its_status_and_restarts_only_on_ok);
    RUN_TEST(nvs_seed_replies_its_reason_and_never_restarts);
    RUN_TEST(the_two_stored_state_verbs_reply_a_reason_and_never_restart);
    RUN_TEST(nvs_verify_carries_the_handler_bytes_and_never_restarts);
    RUN_TEST(the_radio_read_backs_carry_their_line_and_never_restart);
    RUN_TEST(the_camera_command_carries_its_byte_and_replies_the_status);
    RUN_TEST(a_camera_command_without_its_byte_is_discarded);
#endif
    return UNITY_END();
}
