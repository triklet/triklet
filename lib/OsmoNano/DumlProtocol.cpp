#include "DumlProtocol.h"

#include <string.h>

#include "DjiAdvert.h"

// Everything in DUML is little-endian except the sequence number.
static uint16_t rd16le(const uint8_t *p)
{
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t rd32le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

bool dumlClassifyManufacturer(const uint8_t *md, uint8_t len)
{
    uint8_t model = 0;
    return djiAdvertisedModel(md, len, model) && model == kDumlModelNano;
}

bool dumlAdvertisedAwake(const uint8_t *md, uint8_t len, bool &awake)
{
    // The state is the last byte of the manufacturer field; only two values
    // have been observed. A third is refused, not folded into "not awake",
    // which would show a camera in an unrecorded state as a confident "asleep".
    if (md == nullptr || len == 0)
    {
        return false;
    }
    const uint8_t state = md[len - 1];
    if (state != kDumlAdvAwake && state != kDumlAdvAsleep)
    {
        return false;
    }
    awake = (state == kDumlAdvAwake);
    return true;
}

uint8_t dumlCrc8(const uint8_t *data, uint16_t len)
{
    uint8_t crc = 0x77;
    for (uint16_t i = 0; i < len; i++)
    {
        crc ^= data[i];
        for (uint8_t b = 0; b < 8; b++)
        {
            crc = (crc & 1) ? (uint8_t)((crc >> 1) ^ 0x8C) : (uint8_t)(crc >> 1);
        }
    }
    return crc;
}

uint16_t dumlCrc16(const uint8_t *data, uint16_t len)
{
    uint16_t crc = 0x3692;
    for (uint16_t i = 0; i < len; i++)
    {
        crc ^= data[i];
        for (uint8_t b = 0; b < 8; b++)
        {
            crc = (crc & 1) ? (uint16_t)((crc >> 1) ^ 0x8408) : (uint16_t)(crc >> 1);
        }
    }
    return crc;
}

bool dumlSelfTest()
{
    // A frame neither this file nor the host tools produced: without it a wrong
    // seed reads as a camera that does not implement the command.
    static const uint8_t kForeign[] = {0x55, 0x0E, 0x04, 0x66, 0x2A, 0x28, 0xDE,
                                       0x2F, 0x40, 0x00, 0x4F, 0x01, 0x54, 0xC8};
    // Through the parser, so the check also covers the spans the parser CRCs
    // over.
    DumlFrame f;
    return dumlParse(kForeign, (uint16_t)sizeof(kForeign), f) == DumlParseResult::ValidFrame;
}

// Writes the 11-byte header and 2-byte trailer around a payload already placed
// at out[11 .. total-3], so a payload built in pieces needs no staging buffer.
static void frameAround(uint8_t cmdSet, uint8_t cmdId, uint8_t flags, uint16_t seq,
                        uint8_t receiver, uint8_t *out, uint16_t total)
{
    out[0] = kDumlMagic;
    out[1] = (uint8_t)(total & 0xFF);
    out[2] = (uint8_t)((1u << 2) | (total >> 8)); // version 1 above a 10-bit length
    out[3] = dumlCrc8(out, 3);
    out[4] = kDumlSenderApp;
    out[5] = receiver;
    out[6] = (uint8_t)(seq >> 8); // BIG-endian, unlike everything else here
    out[7] = (uint8_t)(seq & 0xFF);
    out[8] = flags;
    out[9] = cmdSet;
    out[10] = cmdId;

    const uint16_t crc = dumlCrc16(out, (uint16_t)(total - 2));
    out[total - 2] = (uint8_t)(crc & 0xFF);
    out[total - 1] = (uint8_t)(crc >> 8);
}

bool dumlBuild(uint8_t cmdSet, uint8_t cmdId, uint8_t flags, uint16_t seq,
               const uint8_t *payload, uint8_t payloadLen, uint8_t receiver,
               uint8_t *out, uint16_t outCap, uint16_t &outLen)
{
    if (out == nullptr || (payload == nullptr && payloadLen > 0))
    {
        return false;
    }
    // payloadLen is a byte, so the 10-bit length cannot overflow.
    const uint16_t total = (uint16_t)(kDumlOverhead + payloadLen);
    if (total > outCap)
    {
        return false;
    }
    if (payloadLen > 0)
    {
        memcpy(out + 11, payload, payloadLen);
    }
    frameAround(cmdSet, cmdId, flags, seq, receiver, out, total);
    outLen = total;
    return true;
}

DumlParseResult dumlParse(const uint8_t *data, uint16_t len, DumlFrame &f)
{
    // The declared length is what the CRC-16 covers; trusting `len` would
    // report a good frame with trailing bytes as corrupt.
    uint16_t total = 0;
    if (len < kDumlOverhead || !djiDumlFrameLength(data, len, total) || total < kDumlOverhead || total > len)
    {
        return DumlParseResult::NoFrame;
    }

    // Both CRCs before any field is exposed.
    if (dumlCrc8(data, 3) != data[3] ||
        dumlCrc16(data, (uint16_t)(total - 2)) != rd16le(data + total - 2))
    {
        f = DumlFrame();
        return DumlParseResult::InvalidFrame;
    }

    f.sender = data[4];
    f.receiver = data[5];
    f.seq = (uint16_t)(((uint16_t)data[6] << 8) | data[7]);
    f.flags = data[8];
    f.cmdSet = data[9];
    f.cmdId = data[10];
    f.payload = data + 11;
    f.payloadLen = (uint16_t)(total - kDumlOverhead);
    f.frameLen = total;
    return DumlParseResult::ValidFrame;
}

bool dumlBuildRecord(bool start, uint16_t seq, uint8_t *out, uint16_t outCap, uint16_t &outLen)
{
    // Each is one frame; the stop must stay reachable when everything else has
    // gone wrong.
    const uint8_t arg = start ? 0x01 : 0x00;
    return dumlBuild(kDumlSetCamera, kDumlIdRecord, kDumlRequest, seq, &arg, 1, kDumlRecvCamera, out,
                     outCap, outLen);
}

bool dumlBuildShootPhoto(uint16_t seq, uint8_t *out, uint16_t outCap, uint16_t &outLen)
{
    // A DIFFERENT COMMAND from record: 0x02/0x02 fired in Photo mode is refused
    // with status `df` (press and release alike, five replies across two
    // shots), while 0x02/0x01 is acknowledged `00`, decrements the
    // remaining-photo count by one and raises cam_status byte 0 to 0x09 for
    // under a second.
    //
    // There is no release: `[01]` is a trigger, not a state, and a burst preset
    // set on the body completes on its own.
    const uint8_t arg = 0x01;
    return dumlBuild(kDumlSetCamera, kDumlIdShootPhoto, kDumlRequest, seq, &arg, 1, kDumlRecvCamera,
                     out, outCap, outLen);
}

bool dumlBuildSetMode(uint8_t mode, uint16_t seq, uint8_t *out, uint16_t outCap, uint16_t &outLen)
{
    // Only the two modes a run has driven. Change Mode cycles the enabled-mode
    // list, and an unwatched code could dead-end in a mode the camera cannot
    // leave (the GoPro driver did).
    if (mode != kDumlModeVideo && mode != kDumlModePhoto)
    {
        return false;
    }
    return dumlBuild(kDumlSetCamera, kDumlIdSetMode, kDumlRequest, seq, &mode, 1, kDumlRecvCamera, out,
                     outCap, outLen);
}

bool dumlBuildPhotoSubMode(bool burst, uint16_t seq, uint8_t *out, uint16_t outCap,
                           uint16_t &outLen)
{
    // Only the two payloads the bench sent: the constant pair, or single.
    const uint32_t ms = burst ? kDumlBurstDurationMs : 0;
    const uint8_t count = burst ? kDumlBurstCount : 1;
    const uint8_t arg[8] = {0x01, 0x05, 0x00,
                            (uint8_t)(ms & 0xFF), (uint8_t)((ms >> 8) & 0xFF),
                            (uint8_t)((ms >> 16) & 0xFF), (uint8_t)((ms >> 24) & 0xFF), count};
    return dumlBuild(kDumlSetCamera, kDumlIdPhotoSubMode, kDumlRequest, seq, arg, sizeof arg,
                     kDumlRecvCamera, out, outCap, outLen);
}

CameraMode dumlModeToCameraMode(uint8_t dial, DumlPhotoSubMode sub)
{
    switch (dial)
    {
    case kDumlModeVideo:
        return CameraMode::Video;
    case kDumlModePhoto:
        return sub == DumlPhotoSubMode::Burst ? CameraMode::Burst : CameraMode::Photo;
    default:
        return CameraMode::Other;
    }
}

bool dumlBuildWake(uint16_t seq, uint8_t *out, uint16_t outCap, uint16_t &outLen)
{
    static const uint8_t kZero[4] = {0, 0, 0, 0};
    return dumlBuild(kDumlSetWake, kDumlIdWake, kDumlRequest, seq, kZero, 4, kDumlRecvWake, out,
                     outCap, outLen);
}

bool dumlBridgeIdentifier(const uint8_t *addr, char *out, uint8_t cap)
{
    static const char kHex[] = "0123456789ABCDEF";
    if (addr == nullptr || out == nullptr || cap < (uint8_t)(kDumlIdentifierChars + 1))
    {
        return false;
    }
    uint8_t w = 0;
    while (kDumlIdentifierPrefix[w] != '\0')
    {
        out[w] = kDumlIdentifierPrefix[w];
        w++;
    }
    // Most significant byte first, the reverse of the stack's order.
    for (int8_t i = 5; i >= 0; i--)
    {
        out[w++] = kHex[addr[i] >> 4];
        out[w++] = kHex[addr[i] & 0x0F];
    }
    out[w] = '\0';
    return true;
}

bool dumlBuildSessionOpen(uint16_t seq, uint8_t *out, uint16_t outCap, uint16_t &outLen)
{
    static const uint8_t kOpen[2] = {0x04, 0x00};
    return dumlBuild(kDumlSetGeneral, kDumlIdSessionOpen, kDumlRequest, seq, kOpen, 2,
                     kDumlRecvSession, out, outCap, outLen);
}

bool dumlBuildSetPairingPin(const char *identifier, const char *token, uint16_t seq,
                            uint8_t *out, uint16_t outCap, uint16_t &outLen)
{
    if (identifier == nullptr || token == nullptr || out == nullptr)
    {
        return false;
    }
    // Two u8 string lengths inside a u8 payload length: 2 + a + b <= 255.
    // Checked before anything is written, so a refusal leaves `out` untouched.
    const size_t a = strlen(identifier);
    const size_t b = strlen(token);
    if (a > 255 || b > 255 || 2 + a + b > 255)
    {
        return false;
    }
    const uint16_t total = (uint16_t)(kDumlOverhead + 2 + a + b);
    if (total > outCap)
    {
        return false;
    }

    uint8_t *p = out + 11;
    *p++ = (uint8_t)a;
    memcpy(p, identifier, a);
    p += a;
    *p++ = (uint8_t)b;
    memcpy(p, token, b);

    frameAround(kDumlSetPairing, kDumlIdSetPairingPin, kDumlRequest, seq, kDumlRecvWifi, out, total);
    outLen = total;
    return true;
}

bool dumlBuildPairingApproval(uint16_t seq, uint8_t *out, uint16_t outCap, uint16_t &outLen)
{
    // RESPONSE flags on an app-originated frame: it answers the camera's
    // prompt.
    static const uint8_t kApproved = 0x00;
    return dumlBuild(kDumlSetPairing, kDumlIdPairingApproval, kDumlResponse, seq, &kApproved, 1,
                     kDumlRecvWifi, out, outCap, outLen);
}

bool dumlPairingStatus(const uint8_t *payload, uint16_t len, DumlPairingStatus &s)
{
    if (payload == nullptr || len < 2 || payload[0] != 0x00)
    {
        return false;
    }
    switch (payload[1])
    {
    case 0x01:
        s = DumlPairingStatus::AlreadyPaired;
        return true;
    case 0x02:
        s = DumlPairingStatus::ApprovalRequired;
        return true;
    default:
        return false;
    }
}

static bool camStatusState(const uint8_t *payload, uint16_t len, uint8_t &state)
{
    if (payload == nullptr || len < 1)
    {
        return false;
    }
    state = payload[0];
    return true;
}

bool dumlCamStatusRecording(const uint8_t *payload, uint16_t len, bool &recording)
{
    uint8_t state = 0;
    if (!camStatusState(payload, len, state))
    {
        return false;
    }
    // Finalising (0xC1) sets this bit too; ask dumlCamStatusFinalising as well
    // before showing a timer.
    recording = (state & kDumlStateRecordingBit) != 0;
    return true;
}

bool dumlCamStatusFinalising(const uint8_t *payload, uint16_t len, bool &finalising)
{
    uint8_t state = 0;
    if (!camStatusState(payload, len, state))
    {
        return false;
    }
    // Bit 6 alongside bit 7: undocumented, observed twice in the one stop run,
    // and the elapsed counter clears under it.
    finalising = (state & kDumlStateRecordingBit) != 0 &&
                 (state & kDumlStateFinalisingBit) != 0;
    return true;
}

bool dumlCamStatusPhotoState(const uint8_t *payload, uint16_t len, uint8_t &photoState)
{
    uint8_t state = 0;
    if (!camStatusState(payload, len, state))
    {
        return false;
    }
    photoState = (uint8_t)((state >> 3) & 0x07);
    return true;
}

bool dumlCamStatusElapsed(const uint8_t *payload, uint16_t len, uint16_t &seconds)
{
    if (payload == nullptr || len < 31)
    {
        return false;
    }
    seconds = rd16le(payload + 29);
    return true;
}

bool dumlBatteryPercent(const uint8_t *payload, uint16_t len, uint8_t &percent)
{
    if (payload == nullptr || len < 21)
    {
        return false;
    }
    const uint8_t p = payload[20];
    if (p > 100)
    {
        return false; // the OSD shows a percentage; a byte that is not one is not it
    }
    percent = p;
    return true;
}

bool dumlParseParam(const uint8_t *payload, uint16_t len, DumlParam &p)
{
    if (payload == nullptr || len < kDumlParamHeader)
    {
        return false;
    }
    if (payload[0] != 0x02 || payload[1] != 0x06 || payload[2] != 0x00 || payload[3] != 0x00)
    {
        return false;
    }

    const uint16_t total = rd16le(payload + 11);
    const uint16_t nlen = rd16le(payload + 13);

    // The corpus holds this on 2256 of 2256: the declared total is the payload
    // minus the 13 bytes before it. A frame that fails it is not this layout.
    if (total + 13 != len)
    {
        return false;
    }
    const uint16_t afterName = (uint16_t)(kDumlParamHeader + nlen);
    if (afterName + kDumlParamGap + 2 > len)
    {
        return false;
    }
    const uint16_t vlenOff = (uint16_t)(afterName + kDumlParamGap);
    const uint16_t vlen = rd16le(payload + vlenOff);
    if (vlenOff + 2 + vlen != len)
    {
        return false; // the second invariant, len(rest) - 8 == vlen
    }

    p.index = rd32le(payload + 4);
    p.name = (const char *)(payload + kDumlParamHeader);
    p.nameLen = nlen;
    p.value = payload + vlenOff + 2;
    p.valueLen = vlen;
    return true;
}

bool dumlParamNameIs(const DumlParam &p, const char *name)
{
    if (name == nullptr || p.name == nullptr)
    {
        return false;
    }
    const size_t n = strlen(name);
    return n == p.nameLen && memcmp(p.name, name, n) == 0;
}

bool dumlParamCamMode(const DumlParam &p, DumlCamMode &m)
{
    if (!dumlParamNameIs(p, "cam_status") || p.valueLen < 5)
    {
        return false;
    }
    m.subState = p.value[3];
    m.mode = p.value[4];
    return true;
}

bool dumlParamCamStorage(const DumlParam &p, DumlCamStorage &s)
{
    // 38, not 40: the fields read end at @38; refuse only what is too short for
    // what is asked.
    if (!dumlParamNameIs(p, "cam_storage") || p.valueLen < 38)
    {
        return false;
    }
    s.cameraFreeMib = rd32le(p.value + 28);
    s.remainingPhotos = rd32le(p.value + 32);
    s.videoSeconds = rd16le(p.value + 36);
    return true;
}

bool dumlCamStatusRemainingPhotos(const uint8_t *payload, uint16_t len, uint16_t &photos)
{
    if (payload == nullptr || len < 15)
    {
        return false;
    }
    photos = rd16le(payload + 13);
    return true;
}

bool dumlCamStatusRemainingVideoSeconds(const uint8_t *payload, uint16_t len,
                                        uint16_t &seconds)
{
    if (payload == nullptr || len < 19)
    {
        return false;
    }
    seconds = rd16le(payload + 17);
    return true;
}

bool dumlCamStatusMode(const uint8_t *payload, uint16_t len, uint8_t &mode)
{
    // 58, not 60: @57 is the last byte read (same rule as dumlParamCamStorage).
    if (payload == nullptr || len < 58)
    {
        return false;
    }
    mode = payload[57];
    return true;
}
