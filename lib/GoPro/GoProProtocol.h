#pragma once

#include <stdint.h>

#include "CameraMode.h"
#include "CameraModel.h"

// Open GoPro BLE 2.0 byte layer: bytes in, bytes out, no BLE, allocation or
// clock. A message is split into <=20-byte packets, the first with a length
// header, the rest with a continuation counter. Sends are one general (5-bit)
// packet; receives are reassembled. A response is a status and
// [id][len][value] triplets.

// GP-XXXX is b5f9XXXX-aa8d-11e3-9046-0002a5d5c51b.

static const uint16_t kGoProServiceUuid16 = 0xFEA6;

extern const char kGoProCommandReqUuid[];  // GP-0072, write
extern const char kGoProCommandRspUuid[];  // GP-0073, notify
extern const char kGoProSettingsReqUuid[]; // GP-0074, write
extern const char kGoProSettingsRspUuid[]; // GP-0075, notify
extern const char kGoProQueryReqUuid[];    // GP-0076, write
extern const char kGoProQueryRspUuid[];    // GP-0077, notify

// Manufacturer data: company id 0xF202 (little-endian), schema at 2, status at
// 3, then (schemas 2 and 3) the model number Get Hardware Info answers.
static const uint8_t kGoProCompanyIdLo = 0xF2;
static const uint8_t kGoProCompanyIdHi = 0x02;
static const uint8_t kGoProStatusAwakeBit = 1u << 0; // 0 low power, 1 awake
static const uint8_t kGoProAdvertModelAt = 4;        // raw offset, after schema and status

// `md` includes the two company-id bytes as NimBLE presents them.
bool goproClassifyManufacturer(const uint8_t *md, uint8_t len);
bool goproAdvertisedAwake(const uint8_t *md, uint8_t len, bool &awake);
// False for a schema other than 2 or 3, whose layout is not known.
bool goproAdvertisedModel(const uint8_t *md, uint8_t len, uint32_t &id);

// The most a general (5-bit) packet carries after its one header byte.
static const uint8_t kGoProGeneralPayloadMax = 19;

// One general packet: [len][payload]. Returns bytes written, or 0 if it does
// not fit (cap short, or > 19).
uint8_t goproFrameGeneral(const uint8_t *payload, uint8_t len, uint8_t *out, uint8_t cap);

// Reassembles a response spanning several notifications, in a fixed buffer.
// Command answers fit 128 bytes; the preset-status reply needs room for user
// presets. 13-bit length headers only; the 16-bit form is refused.
class GoProReassemblerBase
{
public:
    static const uint16_t kMaxPayload = 1024;
    static const uint16_t kCommandPayload = 128;

    GoProReassemblerBase(const GoProReassemblerBase &) = delete;
    GoProReassemblerBase &operator=(const GoProReassemblerBase &) = delete;

    void reset();

    // False and reset on a malformed or over-long packet.
    bool feed(const uint8_t *data, uint8_t len);

    bool complete() const { return have_ >= need_ && need_ > 0; }
    const uint8_t *payload() const { return buf_; }
    uint16_t length() const { return need_; }

protected:
    GoProReassemblerBase(uint8_t *buf, uint16_t cap)
        : buf_(buf), cap_(cap) { reset(); }

private:
    uint8_t *const buf_;
    const uint16_t cap_;
    uint16_t need_; // declared length; 0 when no message is open
    uint16_t have_;
    uint8_t counter_; // next expected continuation counter
};

template <uint16_t Cap>
class GoProReassemblerOf : public GoProReassemblerBase
{
public:
    GoProReassemblerOf()
        : GoProReassemblerBase(storage_, Cap) {}

private:
    uint8_t storage_[Cap];
};

typedef GoProReassemblerOf<GoProReassemblerBase::kMaxPayload> GoProReassembler;
typedef GoProReassemblerOf<GoProReassemblerBase::kCommandPayload> GoProCommandReassembler;

static const uint8_t kGoProIdSetShutter = 0x01;       // command
static const uint8_t kGoProIdGetHardwareInfo = 0x3C;  // command
static const uint8_t kGoProIdLoadPresetGroup = 0x3E;  // command
static const uint8_t kGoProIdLoadPreset = 0x40;       // command
static const uint8_t kGoProSettingKeepAlive = 0x5B;   // setting, not command
static const uint8_t kGoProIdGetStatuses = 0x13;      // query
static const uint8_t kGoProIdRegisterStatuses = 0x53; // query
static const uint8_t kGoProIdStatusPush = 0x93;       // a registered status's change
static const uint8_t kGoProFeatureQuery = 0xF5;       // protobuf, query characteristic
static const uint8_t kGoProActionGetPresetStatus = 0x72;
static const uint8_t kGoProActionPresetStatus = 0xF2; // the reply's action id

// Command characteristic, [id, 0x01, on]: starts encoding or a capture, or
// stops.
uint8_t goproBuildSetShutter(bool on, uint8_t *out, uint8_t cap);

// Command characteristic, [id, 0x02, hi, lo].
static const uint16_t kGoProPresetGroupVideo = 1000;
static const uint16_t kGoProPresetGroupPhoto = 1001;
static const uint16_t kGoProPresetGroupTimelapse = 1002;
uint8_t goproBuildLoadPresetGroup(uint16_t group, uint8_t *out, uint8_t cap);

// Command characteristic, [id, 0x04, preset BE]. Preset ids differ across
// cameras and firmware, so they are discovered at connect.
uint8_t goproBuildLoadPreset(uint32_t presetId, uint8_t *out, uint8_t cap);

// Protobuf RequestGetPresetStatus (use_constant_setting_ids, include_hidden, no
// registrations) on the query characteristic. The answer is
// [feature, kGoProActionPresetStatus] and a reassembled NotifyPresetStatus.
uint8_t goproBuildGetPresetStatus(uint8_t *out, uint8_t cap);

// The Photo group's single (flat mode 16) and burst (19) presets.
struct GoProPhotoPresets
{
    bool haveSingle;
    uint32_t single;
    bool haveBurst;
    uint32_t burst;

    GoProPhotoPresets()
        : haveSingle(false), single(0), haveBurst(false), burst(0) {}
};

// Reads a NotifyPresetStatus (after its feature and action bytes); the first
// preset of each flat mode in listed order wins, so a factory preset beats a
// user one. Reads only PresetGroup.preset_array (2) and Preset.id / Preset.mode
// (1, 2). False on a malformed message, leaving `out` unchanged.
bool goproFindPhotoPresets(const uint8_t *msg, uint16_t len, GoProPhotoPresets &out);

// Settings characteristic, [id, 0x01, 0x42]; sent every ~3 s while connected.
uint8_t goproBuildKeepAlive(uint8_t *out, uint8_t cap);

// General Sub Mode: settings characteristic, [239, 0x01, flat mode].
static const uint8_t kGoProSettingSubMode = 239;
uint8_t goproBuildSetSubMode(uint8_t flatMode, uint8_t *out, uint8_t cap);

// [id]; polled until success, which says the camera's BLE is ready.
uint8_t goproBuildGetHardwareInfo(uint8_t *out, uint8_t cap);

// [id, status, length-prefixed fields]; the first is the big-endian model
// number.
bool goproParseHardwareModel(const uint8_t *payload, uint16_t len, uint32_t &modelNumber);

// The response carries current values; a kGoProIdStatusPush follows each
// change.
uint8_t goproBuildRegisterStatuses(const uint8_t *ids, uint8_t count, uint8_t *out, uint8_t cap);

// Answered like the register response. Pushes come only on change, so the
// driver also polls to keep fields from aging out.
uint8_t goproBuildGetStatuses(const uint8_t *ids, uint8_t count, uint8_t *out, uint8_t cap);

static const uint8_t kGoProStatusBusy = 8;          // bool
static const uint8_t kGoProStatusEncoding = 10;     // bool: recording
static const uint8_t kGoProStatusEncodingSecs = 13; // u32: elapsed
static const uint8_t kGoProStatusStorage = 33;      // enum: SD status
static const uint8_t kGoProStatusRemainPhotos = 34; // u32
static const uint8_t kGoProStatusRemainVideo = 35;  // u32 seconds
static const uint8_t kGoProStatusBatteryPct = 70;   // u8
static const uint8_t kGoProStatusReady = 82;        // bool
static const uint8_t kGoProStatusFlatmode = 89;     // u8: current flat mode
static const uint8_t kGoProStatusPresetGroup = 96;  // u32

static const uint32_t kGoProFlatVideo = 12; // the rest are the Photo group's
static const uint32_t kGoProFlatPhotoSingle = 16;
static const uint32_t kGoProFlatPhoto17 = 17;
static const uint32_t kGoProFlatPhotoNight = 18;
static const uint32_t kGoProFlatPhotoBurst = 19;

// Models that reach Photo and Burst by General Sub Mode, not by Load Preset.
bool goproSelectsBySubMode(CameraModel model);

// Every flat mode not named above is Other.
CameraMode goproFlatModeToCameraMode(uint32_t flat);

// A command response is [cmdId, status, ...]; status 0 is success.
struct GoProCommandResponse
{
    uint8_t id;
    uint8_t status;
    bool ok() const { return status == 0; }
};
bool goproParseCommandResponse(const uint8_t *payload, uint16_t len, GoProCommandResponse &out);

// [queryId, status, (id,len,value)*]: calls `sink` per triplet. False on a
// truncated run.
typedef void (*GoProStatusSink)(void *ctx, uint8_t id, const uint8_t *value, uint8_t len);
bool goproParseStatusValues(const uint8_t *payload, uint16_t len,
                            GoProStatusSink sink, void *ctx);

uint32_t goproReadUint(const uint8_t *value, uint8_t len);
