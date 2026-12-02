#include "RsdkProtocol.h"

#include <string.h>

namespace
{
uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

void wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

// The camera id the probe sent in record control and, byte-swapped, in the mode
// switch; both were acknowledged, so each is kept as sent.
const uint8_t kRecordTarget[4] = {0x00, 0x00, 0xFF, 0x33};
const uint8_t kModeTarget[4] = {0x00, 0x00, 0x33, 0xFF};
const uint8_t kModeTrailer[4] = {0x01, 0x47, 0x39, 0x36};

bool buildCommand(uint8_t cmdSet, uint8_t cmdId, const uint8_t *p, uint8_t n, uint16_t seq, uint8_t *out,
                  uint16_t outCap, uint16_t &outLen)
{
    return rsdkBuild(kRsdkTypeCommand, seq, cmdSet, cmdId, p, n, out, outCap, outLen);
}
} // namespace

uint16_t rsdkCrc16(const uint8_t *data, uint16_t len)
{
    uint16_t crc = 0x3AA3;
    for (uint16_t i = 0; i < len; i++)
    {
        crc ^= data[i];
        for (uint8_t b = 0; b < 8; b++)
        {
            crc = (crc & 1) ? (uint16_t)((crc >> 1) ^ 0xA001) : (uint16_t)(crc >> 1);
        }
    }
    return crc;
}

uint32_t rsdkCrc32(const uint8_t *data, uint16_t len)
{
    uint32_t crc = 0x3AA3;
    for (uint16_t i = 0; i < len; i++)
    {
        crc ^= data[i];
        for (uint8_t b = 0; b < 8; b++)
        {
            crc = (crc & 1) ? ((crc >> 1) ^ 0xEDB88320u) : (crc >> 1);
        }
    }
    return crc;
}

bool rsdkSelfTest()
{
    // The camera's reply to the probe's mode switch: a frame neither this file
    // nor the probe built, with the reserved bytes it filled in.
    static const uint8_t kForeign[] = {0xAA, 0x13, 0x00, 0x20, 0x00, 0x41, 0x40, 0x31, 0x51, 0x21,
                                       0x87, 0xF4, 0x1D, 0x03, 0x00, 0x77, 0xCD, 0xBF, 0x97};
    RsdkFrame f;
    return rsdkParse(kForeign, (uint16_t)sizeof kForeign, f) == RsdkParseResult::ValidFrame && f.seq == 0x2151;
}

bool rsdkBuild(uint8_t type, uint16_t seq, uint8_t cmdSet, uint8_t cmdId, const uint8_t *payload,
               uint8_t payloadLen, uint8_t *out, uint16_t outCap, uint16_t &outLen)
{
    if (out == nullptr || (payload == nullptr && payloadLen > 0))
    {
        return false;
    }
    const uint16_t total = (uint16_t)(kRsdkOverhead + payloadLen);
    if (total > outCap)
    {
        return false;
    }
    out[0] = kRsdkMagic;
    out[1] = (uint8_t)(total & 0xFF);
    out[2] = (uint8_t)(total >> 8);
    out[3] = type;
    memset(out + 4, 0, 4);
    out[8] = (uint8_t)(seq & 0xFF);
    out[9] = (uint8_t)(seq >> 8);
    const uint16_t head = rsdkCrc16(out, 10);
    out[10] = (uint8_t)(head & 0xFF);
    out[11] = (uint8_t)(head >> 8);
    out[12] = cmdSet;
    out[13] = cmdId;
    if (payloadLen > 0)
    {
        memcpy(out + 14, payload, payloadLen);
    }
    wr32(out + total - 4, rsdkCrc32(out, (uint16_t)(total - 4)));
    outLen = total;
    return true;
}

RsdkParseResult rsdkParse(const uint8_t *data, uint16_t len, RsdkFrame &f)
{
    if (data == nullptr || len < kRsdkOverhead || data[0] != kRsdkMagic)
    {
        return RsdkParseResult::NoFrame;
    }
    const uint16_t total = rd16(data + 1) & 0x03FF;
    if (total < kRsdkOverhead || total > len)
    {
        return RsdkParseResult::NoFrame;
    }
    if (rsdkCrc16(data, 10) != rd16(data + 10) || rsdkCrc32(data, (uint16_t)(total - 4)) != rd32(data + total - 4))
    {
        f = RsdkFrame();
        return RsdkParseResult::InvalidFrame;
    }
    f.type = data[3];
    f.seq = rd16(data + 8);
    f.cmdSet = data[12];
    f.cmdId = data[13];
    f.payload = data + 14;
    f.payloadLen = (uint16_t)(total - kRsdkOverhead);
    f.frameLen = total;
    return RsdkParseResult::ValidFrame;
}

uint32_t rsdkBridgeDeviceId(const uint8_t addr[6])
{
    // The three bytes that differ between boards of one vendor, under a fixed
    // top byte so the id is never zero and never a camera's.
    return 0x54000000u | ((uint32_t)addr[2] << 16) | ((uint32_t)addr[1] << 8) | addr[0];
}

bool rsdkBuildConnectRequest(uint32_t deviceId, const uint8_t addr[6], uint8_t verifyMode, uint16_t verifyData,
                             uint16_t seq, uint8_t *out, uint16_t outCap, uint16_t &outLen)
{
    if (addr == nullptr)
    {
        return false;
    }
    // The device id, the address field as a length and 16 bytes, two reserved
    // fields, the verify mode and data, then four reserved bytes.
    uint8_t p[33] = {0};
    wr32(p, deviceId);
    p[4] = 6;
    for (uint8_t i = 0; i < 6; i++)
    {
        p[5 + i] = addr[5 - i]; // as printed, most significant first
    }
    p[26] = verifyMode;
    p[27] = (uint8_t)(verifyData & 0xFF);
    p[28] = (uint8_t)(verifyData >> 8);
    return buildCommand(kRsdkSetGeneral, kRsdkIdConnect, p, sizeof p, seq, out, outCap, outLen);
}

bool rsdkBuildConnectAck(uint32_t deviceId, uint16_t seq, uint8_t *out, uint16_t outCap, uint16_t &outLen)
{
    uint8_t p[9] = {0};
    wr32(p, deviceId);
    return rsdkBuild(kRsdkTypeAck, seq, kRsdkSetGeneral, kRsdkIdConnect, p, sizeof p, out, outCap, outLen);
}

bool rsdkConnectReply(const uint8_t *payload, uint16_t len, uint32_t &cameraId, uint8_t &ret)
{
    if (payload == nullptr || len < 5)
    {
        return false;
    }
    cameraId = rd32(payload);
    ret = payload[4];
    return true;
}

bool rsdkConnectVerdict(const uint8_t *payload, uint16_t len, uint32_t &cameraId, bool &allowed)
{
    if (payload == nullptr || len < 29 || payload[26] != kRsdkVerifyVerdict)
    {
        return false;
    }
    cameraId = rd32(payload);
    allowed = rd16(payload + 27) == 0;
    return true;
}

bool rsdkBuildSubscribe(uint16_t seq, uint8_t *out, uint16_t outCap, uint16_t &outLen)
{
    // Periodic and on change, at the interval the probe asked for.
    static const uint8_t kSubscribe[6] = {0x03, 0x14, 0x00, 0x00, 0x00, 0x00};
    return buildCommand(kRsdkSetCamera, kRsdkIdSubscribe, kSubscribe, sizeof kSubscribe, seq, out, outCap, outLen);
}

bool rsdkBuildRecord(bool start, uint16_t seq, uint8_t *out, uint16_t outCap, uint16_t &outLen)
{
    uint8_t p[9] = {0};
    memcpy(p, kRecordTarget, 4);
    p[4] = start ? 0x00 : 0x01;
    return buildCommand(kRsdkSetCamera, kRsdkIdRecord, p, sizeof p, seq, out, outCap, outLen);
}

bool rsdkBuildSetMode(CameraMode mode, uint16_t seq, uint8_t *out, uint16_t outCap, uint16_t &outLen)
{
    // Only the two modes a run has driven (Change Mode cycles the enabled
    // list); Burst is not provided by this model.
    if (mode != CameraMode::Video && mode != CameraMode::Photo)
    {
        return false;
    }
    uint8_t p[9];
    memcpy(p, kModeTarget, 4);
    p[4] = mode == CameraMode::Video ? kRsdkModeVideo : kRsdkModePhoto;
    memcpy(p + 5, kModeTrailer, 4);
    return buildCommand(kRsdkSetCamera, kRsdkIdSetMode, p, sizeof p, seq, out, outCap, outLen);
}

bool rsdkBuildKeyPress(uint8_t key, uint16_t seq, uint8_t *out, uint16_t outCap, uint16_t &outLen)
{
    const uint8_t p[4] = {key, 0x01, 0x00, 0x00}; // the key, a short press
    return buildCommand(kRsdkSetGeneral, kRsdkIdKeyReport, p, sizeof p, seq, out, outCap, outLen);
}

bool rsdkReplyOk(const uint8_t *payload, uint16_t len)
{
    return payload != nullptr && len >= 1 && payload[0] == 0;
}

bool rsdkParseStatus(const uint8_t *payload, uint16_t len, RsdkStatus &s)
{
    if (payload == nullptr || len < kRsdkStatusMin)
    {
        return false;
    }
    s.mode = payload[0];
    s.status = payload[1];
    s.recordSeconds = rd16(payload + 5);
    s.remainingPhotos = rd32(payload + 19);
    s.remainingSeconds = rd32(payload + 23);
    s.powerMode = payload[28];
    s.battery = payload[37];
    return true;
}

CameraMode rsdkModeToCameraMode(uint8_t mode)
{
    switch (mode)
    {
    case kRsdkModeVideo:
        return CameraMode::Video;
    case kRsdkModePhoto:
        return CameraMode::Photo;
    default:
        return CameraMode::Other;
    }
}

uint8_t rsdkWakeAdvert(const uint8_t camera[6], uint8_t *out)
{
    static const uint8_t kHead[] = {kRsdkWakeAdvertBytes - 1, 0xFF, 'W', 'K', 'P'};
    memcpy(out, kHead, sizeof kHead);
    memcpy(out + sizeof kHead, camera, 6);
    return kRsdkWakeAdvertBytes;
}
