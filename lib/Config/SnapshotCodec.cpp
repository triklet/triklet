#include "SnapshotCodec.h"

#include "RecordFrame.h"

uint32_t snapshotCrc32(const uint8_t *data, uint16_t len)
{
    uint32_t crc = 0xFFFFFFFFu;
    for (uint16_t i = 0; i < len; i++)
    {
        crc ^= data[i];
        for (uint8_t bit = 0; bit < 8; bit++)
        {
            // Branchless reduction: the mask is all ones when the low bit is set.
            crc = (crc >> 1) ^ (0xEDB88320u & (uint32_t)(-(int32_t)(crc & 1u)));
        }
    }
    return crc ^ 0xFFFFFFFFu;
}

namespace
{

void put8(uint8_t *&p, uint8_t v)
{
    *p++ = v;
}

void put16(uint8_t *&p, uint16_t v)
{
    lePut(p, v, 2);
    p += 2;
}

void put32(uint8_t *&p, uint32_t v)
{
    lePut(p, v, 4);
    p += 4;
}

// Fixed width including the terminator, zero-filled: a shorter name never
// shifts what follows.
void putText(uint8_t *&p, const char *s, uint8_t bytes)
{
    uint8_t i = 0;
    for (; i < bytes && s[i] != 0; i++)
        *p++ = (uint8_t)s[i];
    for (; i < bytes; i++)
        *p++ = 0;
}

uint8_t get8(const uint8_t *&p)
{
    return *p++;
}

uint16_t get16(const uint8_t *&p)
{
    const uint16_t v = (uint16_t)leGet(p, 2);
    p += 2;
    return v;
}

uint32_t get32(const uint8_t *&p)
{
    const uint32_t v = leGet(p, 4);
    p += 4;
    return v;
}

// The last byte is forced to 0 so an unterminated field cannot overrun.
void getText(const uint8_t *&p, char *dst, uint8_t bytes)
{
    for (uint8_t i = 0; i < bytes; i++)
        dst[i] = (char)*p++;
    dst[bytes - 1] = 0;
}

void putControl(uint8_t *&p, const ControlConfig &c)
{
    put8(p, (uint8_t)c.kind);
    put8(p, c.aux);
    put16(p, c.range.min);
    put16(p, c.range.max);
    put16(p, c.boundaryUs);
    put8(p, c.cycleLow ? 1u : 0u);
    put16(p, c.boundary2Us);
}

void getControl(const uint8_t *&p, ControlConfig &c)
{
    c.kind = (ControlKind)get8(p);
    c.aux = get8(p);
    c.range.min = get16(p);
    c.range.max = get16(p);
    c.boundaryUs = get16(p);
    c.cycleLow = get8(p) != 0;
    c.boundary2Us = get16(p);
}

// The header, then the payload the caller has already written, then the CRC
// over everything before it. Returns the total length.
uint16_t finish(uint8_t *buf, uint8_t *payloadEnd, uint32_t magic, uint16_t schema,
                uint32_t generation)
{
    const uint16_t payload = (uint16_t)(payloadEnd - buf - kSnapshotHeaderBytes);
    uint8_t *h = buf;
    put32(h, magic);
    put16(h, schema);
    put32(h, generation);
    put16(h, payload);

    uint8_t *crcAt = payloadEnd;
    const uint16_t before = (uint16_t)(kSnapshotHeaderBytes + payload);
    put32(crcAt, snapshotCrc32(buf, before));
    return (uint16_t)(before + kSnapshotCrcBytes);
}

} // namespace

uint16_t SnapshotCodec::encodePair(const PairSet &set, uint32_t generation,
                                   uint8_t *buf, uint16_t cap)
{
    if (buf == nullptr || cap < kPairBytes)
    {
        return 0;
    }
    uint8_t *p = buf + kSnapshotHeaderBytes;
    for (uint8_t i = 0; i < kCameraSlots; i++)
    {
        const PairRecord &r = set.records[i];
        put8(p, r.slot);
        put8(p, (uint8_t)r.model);
        put8(p, r.bondLen);
        for (uint8_t b = 0; b < kCameraBondBytes; b++)
            put8(p, r.bond[b]);
    }
    return finish(buf, p, kPairMagic, kPairSchema, generation);
}

uint16_t SnapshotCodec::encodeConfig(const ConfigDocument &doc, uint32_t generation,
                                     uint8_t *buf, uint16_t cap)
{
    if (buf == nullptr || cap < kConfigBytes)
    {
        return 0;
    }
    uint8_t *p = buf + kSnapshotHeaderBytes;
    put16(p, doc.bridge.enabledModes);
    putControl(p, doc.bridge.record);
    putControl(p, doc.bridge.mode);
    putControl(p, doc.bridge.switchCamera);
    put8(p, doc.bridge.osdSend ? 1u : 0u);
    putText(p, doc.bridge.setupSsid, kSetupSsidChars + 1);
    put8(p, doc.bridge.cameraFunction ? 1u : 0u);
    put8(p, doc.bridge.lazyStart ? 1u : 0u);

    for (uint8_t i = 0; i < kCameraSlots; i++)
    {
        const CameraConfig &c = doc.cameras[i];
        put8(p, c.slot);
        putText(p, c.cameraName, kCameraNameChars + 1);
        putText(p, c.osdName, kCameraOsdNameChars + 1);
        put8(p, c.priorityRank);
    }
    return finish(buf, p, kConfigMagic, kConfigSchema, generation);
}

bool SnapshotCodec::peek(const uint8_t *buf, uint16_t len, uint32_t magic, SnapshotHeader &out)
{
    if (buf == nullptr || len < kSnapshotHeaderBytes + kSnapshotCrcBytes)
    {
        return false;
    }
    const uint8_t *p = buf;
    SnapshotHeader h;
    h.magic = get32(p);
    h.schema = get16(p);
    h.generation = get32(p);
    h.length = get16(p);

    if (h.magic != magic)
    {
        return false;
    }
    // The length must account for exactly what arrived: a blob claiming less
    // than it carries would let a second document hide behind the first.
    const uint32_t total = (uint32_t)kSnapshotHeaderBytes + h.length + kSnapshotCrcBytes;
    if (total != len)
    {
        return false;
    }

    const uint8_t *crcAt = buf + kSnapshotHeaderBytes + h.length;
    const uint32_t stored = (uint32_t)crcAt[0] | ((uint32_t)crcAt[1] << 8) |
                            ((uint32_t)crcAt[2] << 16) | ((uint32_t)crcAt[3] << 24);
    if (stored != snapshotCrc32(buf, (uint16_t)(kSnapshotHeaderBytes + h.length)))
    {
        return false;
    }
    out = h;
    return true;
}

bool SnapshotCodec::decodePair(const uint8_t *buf, uint16_t len, PairSet &out)
{
    SnapshotHeader h;
    if (!peek(buf, len, kPairMagic, h) || h.schema != kPairSchema ||
        h.length != kPairBytes - kSnapshotHeaderBytes - kSnapshotCrcBytes)
    {
        return false;
    }
    const uint8_t *p = buf + kSnapshotHeaderBytes;
    for (uint8_t i = 0; i < kCameraSlots; i++)
    {
        PairRecord &r = out.records[i];
        r.slot = get8(p);
        r.model = (CameraModel)get8(p);
        r.bondLen = get8(p);
        for (uint8_t b = 0; b < kCameraBondBytes; b++)
            r.bond[b] = get8(p);
    }
    return true;
}

bool SnapshotCodec::decodeConfig(const uint8_t *buf, uint16_t len, ConfigDocument &out)
{
    SnapshotHeader h;
    if (!peek(buf, len, kConfigMagic, h) || h.schema != kConfigSchema ||
        h.length != kConfigBytes - kSnapshotHeaderBytes - kSnapshotCrcBytes)
    {
        return false;
    }
    const uint8_t *p = buf + kSnapshotHeaderBytes;
    out.bridge.enabledModes = get16(p);
    getControl(p, out.bridge.record);
    getControl(p, out.bridge.mode);
    getControl(p, out.bridge.switchCamera);
    out.bridge.osdSend = get8(p) != 0;
    getText(p, out.bridge.setupSsid, kSetupSsidChars + 1);
    out.bridge.cameraFunction = get8(p) != 0;
    out.bridge.lazyStart = get8(p) != 0;

    for (uint8_t i = 0; i < kCameraSlots; i++)
    {
        CameraConfig &c = out.cameras[i];
        c.slot = get8(p);
        getText(p, c.cameraName, kCameraNameChars + 1);
        getText(p, c.osdName, kCameraOsdNameChars + 1);
        c.priorityRank = get8(p);
    }
    return true;
}
