#include "GoProProtocol.h"

#include "CameraAdvert.h"

// GP-XXXX is b5f9XXXX-aa8d-11e3-9046-0002a5d5c51b (Open GoPro, BLE setup).
const char kGoProCommandReqUuid[] = "b5f90072-aa8d-11e3-9046-0002a5d5c51b";
const char kGoProCommandRspUuid[] = "b5f90073-aa8d-11e3-9046-0002a5d5c51b";
const char kGoProSettingsReqUuid[] = "b5f90074-aa8d-11e3-9046-0002a5d5c51b";
const char kGoProSettingsRspUuid[] = "b5f90075-aa8d-11e3-9046-0002a5d5c51b";
const char kGoProQueryReqUuid[] = "b5f90076-aa8d-11e3-9046-0002a5d5c51b";
const char kGoProQueryRspUuid[] = "b5f90077-aa8d-11e3-9046-0002a5d5c51b";

// ---- the advertisement ------------------------------------------------------

// The GoPro's company id is 0xF202 little-endian; the schema and status bytes
// follow (SDK GpBleAdvertisement reads them from offsets 0 and 1 of the field
// body, i.e. offsets 2 and 3 of the raw field).
bool goproClassifyManufacturer(const uint8_t *md, uint8_t len)
{
    return advertCompanyIs(md, len, kGoProCompanyIdLo, kGoProCompanyIdHi);
}

bool goproAdvertisedAwake(const uint8_t *md, uint8_t len, bool &awake)
{
    if (!goproClassifyManufacturer(md, len) || len < 4)
    {
        return false;
    }
    // md[2] is the schema version (2 or 3); md[3] is the camera status byte.
    awake = (md[3] & kGoProStatusAwakeBit) != 0;
    return true;
}

bool goproAdvertisedModel(const uint8_t *md, uint8_t len, uint32_t &id)
{
    if (!goproClassifyManufacturer(md, len) || len <= kGoProAdvertModelAt || (md[2] != 2 && md[2] != 3))
    {
        return false;
    }
    id = md[kGoProAdvertModelAt];
    return true;
}

// The MISSION 1 Pro lists no burst preset; setting 239 moved it to Burst and
// back on the camera.
bool goproSelectsBySubMode(CameraModel model)
{
    static const CameraModel kSubModeModels[] = {CameraModel::Mission1Pro};
    for (CameraModel m : kSubModeModels)
    {
        if (m == model)
        {
            return true;
        }
    }
    return false;
}

// ---- packetisation ----------------------------------------------------------

uint8_t goproFrameGeneral(const uint8_t *payload, uint8_t len, uint8_t *out, uint8_t cap)
{
    // A general packet's header is one byte: the top three bits are zero (start,
    // general) and the low five are the length, so the payload is at most 19 to
    // leave room for the header inside a 20-byte packet.
    if (len > kGoProGeneralPayloadMax || cap < (uint8_t)(1 + len))
    {
        return 0;
    }
    out[0] = len; // 0b000 << 5 | len
    for (uint8_t i = 0; i < len; i++)
        out[1 + i] = payload[i];
    return (uint8_t)(1 + len);
}

void GoProReassemblerBase::reset()
{
    need_ = 0;
    have_ = 0;
    counter_ = 0;
}

bool GoProReassemblerBase::feed(const uint8_t *data, uint8_t len)
{
    if (len == 0)
    {
        return true; // an empty notification carries nothing; ignore it
    }

    const uint8_t header = data[0];
    uint8_t off = 1;

    if ((header & 0x80) == 0)
    {
        // Start packet. The two bits below the start bit say how many length
        // bytes follow in the header.
        const uint8_t kind = (uint8_t)((header >> 5) & 0x03);
        uint16_t declared;
        if (kind == 0) // general, 5-bit length
        {
            declared = (uint16_t)(header & 0x1F);
        }
        else if (kind == 1) // extended 13-bit
        {
            if (len < 2)
            {
                reset();
                return false;
            }
            declared = (uint16_t)(((header & 0x1F) << 8) | data[1]);
            off = 2;
        }
        else
        {
            // Kind 2 is the 16-bit header, for messages of 8192 bytes or more;
            // nothing this bridge asks for is that long and no reassembler
            // could hold it, so it is refused with the reserved kind 3.
            reset();
            return false;
        }

        if (declared == 0 || declared > cap_)
        {
            reset();
            return false;
        }
        need_ = declared;
        have_ = 0;
        counter_ = 0;
    }
    else
    {
        // Continuation packet. Its low four bits are a counter that increments
        // from 0 and wraps after 0xF; a gap means a packet was dropped.
        if (need_ == 0 || (uint8_t)(header & 0x0F) != counter_)
        {
            reset();
            return false;
        }
        counter_ = (uint8_t)((counter_ + 1) & 0x0F);
    }

    for (; off < len && have_ < need_; off++)
    {
        buf_[have_++] = data[off];
    }
    return true;
}

// ---- command builders -------------------------------------------------------

uint8_t goproBuildLoadPreset(uint32_t presetId, uint8_t *out, uint8_t cap)
{
    const uint8_t tlv[] = {kGoProIdLoadPreset, 0x04, (uint8_t)(presetId >> 24), (uint8_t)(presetId >> 16),
                           (uint8_t)(presetId >> 8), (uint8_t)presetId};
    return goproFrameGeneral(tlv, sizeof tlv, out, cap);
}

uint8_t goproBuildGetPresetStatus(uint8_t *out, uint8_t cap)
{
    // RequestGetPresetStatus: field 3 use_constant_setting_ids = true (0x18 01),
    // field 4 include_hidden = true (0x20 01). The probe that measured the
    // reply sent exactly these bytes.
    const uint8_t tlv[] = {kGoProFeatureQuery, kGoProActionGetPresetStatus, 0x18, 0x01, 0x20, 0x01};
    return goproFrameGeneral(tlv, sizeof tlv, out, cap);
}

namespace
{

// The protobuf wire, as far as NotifyPresetStatus needs it. Every read is
// bounded by `end`, and a varint longer than ten bytes is malformed.
bool pbVarint(const uint8_t *&p, const uint8_t *end, uint64_t &v)
{
    v = 0;
    for (uint8_t shift = 0; shift < 70; shift = (uint8_t)(shift + 7))
    {
        if (p >= end)
            return false;
        const uint8_t b = *p++;
        v |= (uint64_t)(b & 0x7F) << shift;
        if ((b & 0x80) == 0)
            return true;
    }
    return false;
}

// One field: its number, its wire type, and either its varint value or the
// bytes of a length-delimited body. Fixed-width fields are stepped over.
struct PbField
{
    uint32_t number;
    uint8_t wire;
    uint64_t value;
    const uint8_t *body;
    uint32_t bodyLen;
};

bool pbNext(const uint8_t *&p, const uint8_t *end, PbField &f)
{
    uint64_t tag;
    if (!pbVarint(p, end, tag))
        return false;
    f.number = (uint32_t)(tag >> 3);
    f.wire = (uint8_t)(tag & 7);
    f.value = 0;
    f.body = nullptr;
    f.bodyLen = 0;
    switch (f.wire)
    {
    case 0:
        return pbVarint(p, end, f.value);
    case 1:
        if (end - p < 8)
            return false;
        p += 8;
        return true;
    case 2: {
        uint64_t n;
        if (!pbVarint(p, end, n) || n > (uint64_t)(end - p))
            return false;
        f.body = p;
        f.bodyLen = (uint32_t)n;
        p += n;
        return true;
    }
    case 5:
        if (end - p < 4)
            return false;
        p += 4;
        return true;
    default:
        return false;
    }
}

} // namespace

bool goproFindPhotoPresets(const uint8_t *msg, uint16_t len, GoProPhotoPresets &out)
{
    if (msg == nullptr)
        return false;
    GoProPhotoPresets found;
    const uint8_t *p = msg, *end = msg + len;
    while (p < end)
    {
        PbField group;
        if (!pbNext(p, end, group))
            return false;
        if (group.number != 1 || group.wire != 2)
            continue; // preset_group_array

        const uint8_t *g = group.body, *gEnd = group.body + group.bodyLen;
        while (g < gEnd)
        {
            PbField preset;
            if (!pbNext(g, gEnd, preset))
                return false;
            if (preset.number != 2 || preset.wire != 2)
                continue; // preset_array

            bool haveId = false, haveMode = false;
            uint32_t id = 0, mode = 0;
            const uint8_t *q = preset.body, *qEnd = preset.body + preset.bodyLen;
            while (q < qEnd)
            {
                PbField f;
                if (!pbNext(q, qEnd, f))
                    return false;
                if (f.wire != 0)
                    continue;
                if (f.number == 1)
                {
                    id = (uint32_t)f.value;
                    haveId = true;
                }
                else if (f.number == 2)
                {
                    mode = (uint32_t)f.value;
                    haveMode = true;
                }
            }
            if (!haveId || !haveMode)
                continue;
            if (mode == kGoProFlatPhotoSingle && !found.haveSingle)
            {
                found.haveSingle = true;
                found.single = id;
            }
            else if (mode == kGoProFlatPhotoBurst && !found.haveBurst)
            {
                found.haveBurst = true;
                found.burst = id;
            }
        }
    }
    out = found;
    return true;
}

CameraMode goproFlatModeToCameraMode(uint32_t flat)
{
    switch (flat)
    {
    case kGoProFlatVideo:
        return CameraMode::Video;
    case kGoProFlatPhotoSingle:
    case kGoProFlatPhoto17:
    case kGoProFlatPhotoNight:
        return CameraMode::Photo;
    case kGoProFlatPhotoBurst:
        return CameraMode::Burst;
    default:
        return CameraMode::Other;
    }
}

uint8_t goproBuildSetShutter(bool on, uint8_t *out, uint8_t cap)
{
    const uint8_t tlv[] = {kGoProIdSetShutter, 0x01, (uint8_t)(on ? 1 : 0)};
    return goproFrameGeneral(tlv, sizeof tlv, out, cap);
}

uint8_t goproBuildLoadPresetGroup(uint16_t group, uint8_t *out, uint8_t cap)
{
    const uint8_t tlv[] = {kGoProIdLoadPresetGroup, 0x02, (uint8_t)(group >> 8), (uint8_t)(group & 0xFF)};
    return goproFrameGeneral(tlv, sizeof tlv, out, cap);
}

uint8_t goproBuildKeepAlive(uint8_t *out, uint8_t cap)
{
    // A one-byte setting write, on the Settings characteristic.
    const uint8_t tlv[] = {kGoProSettingKeepAlive, 0x01, 0x42};
    return goproFrameGeneral(tlv, sizeof tlv, out, cap);
}

uint8_t goproBuildSetSubMode(uint8_t flatMode, uint8_t *out, uint8_t cap)
{
    const uint8_t tlv[] = {kGoProSettingSubMode, 0x01, flatMode};
    return goproFrameGeneral(tlv, sizeof tlv, out, cap);
}

uint8_t goproBuildGetHardwareInfo(uint8_t *out, uint8_t cap)
{
    const uint8_t tlv[] = {kGoProIdGetHardwareInfo};
    return goproFrameGeneral(tlv, sizeof tlv, out, cap);
}

// The two status queries share a shape: the query id, then the ids asked for.
static uint8_t statusQuery(uint8_t query, const uint8_t *ids, uint8_t count, uint8_t *out, uint8_t cap)
{
    if (count > kGoProGeneralPayloadMax - 1)
    {
        return 0;
    }
    uint8_t tlv[kGoProGeneralPayloadMax];
    tlv[0] = query;
    for (uint8_t i = 0; i < count; i++)
        tlv[1 + i] = ids[i];
    return goproFrameGeneral(tlv, (uint8_t)(1 + count), out, cap);
}

uint8_t goproBuildRegisterStatuses(const uint8_t *ids, uint8_t count, uint8_t *out, uint8_t cap)
{
    return statusQuery(kGoProIdRegisterStatuses, ids, count, out, cap);
}

uint8_t goproBuildGetStatuses(const uint8_t *ids, uint8_t count, uint8_t *out, uint8_t cap)
{
    return statusQuery(kGoProIdGetStatuses, ids, count, out, cap);
}

// ---- parsing ----------------------------------------------------------------

bool goproParseCommandResponse(const uint8_t *payload, uint16_t len, GoProCommandResponse &out)
{
    if (len < 2)
    {
        return false;
    }
    out.id = payload[0];
    out.status = payload[1];
    return true;
}

bool goproParseHardwareModel(const uint8_t *payload, uint16_t len, uint32_t &modelNumber)
{
    if (len < 3 || payload[0] != kGoProIdGetHardwareInfo || payload[1] != 0)
    {
        return false;
    }
    const uint8_t n = payload[2];
    if (n == 0 || n > 4 || 3u + n > len)
    {
        return false;
    }
    modelNumber = goproReadUint(payload + 3, n);
    return true;
}

bool goproParseStatusValues(const uint8_t *payload, uint16_t len,
                            GoProStatusSink sink, void *ctx)
{
    // [queryId, status, (id, len, value)*]. A status of non-zero is the camera
    // refusing the query; there are then no triplets to walk.
    if (len < 2)
    {
        return false;
    }
    if (payload[1] != 0)
    {
        return true; // a well-formed refusal, nothing to deliver
    }
    uint16_t i = 2;
    while (i < len)
    {
        if (i + 2 > len)
        {
            return false; // an id with no length
        }
        const uint8_t id = payload[i];
        const uint8_t vlen = payload[i + 1];
        if (i + 2 + vlen > len)
        {
            return false; // a length that runs past the payload
        }
        if (sink)
        {
            sink(ctx, id, payload + i + 2, vlen);
        }
        i = (uint16_t)(i + 2 + vlen);
    }
    return true;
}

uint32_t goproReadUint(const uint8_t *value, uint8_t len)
{
    uint32_t v = 0;
    for (uint8_t i = 0; i < len && i < 4; i++)
    {
        v = (v << 8) | value[i];
    }
    return v;
}
