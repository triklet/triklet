#pragma once

#include <stdint.h>

#include "CameraMode.h"
#include "CameraModel.h"

static const uint16_t kGoProServiceUuid16 = 0xFEA6;

extern const char kGoProCommandReqUuid[];
extern const char kGoProCommandRspUuid[];
extern const char kGoProSettingsReqUuid[];
extern const char kGoProSettingsRspUuid[];
extern const char kGoProQueryReqUuid[];
extern const char kGoProQueryRspUuid[];

static const uint8_t kGoProCompanyIdLo = 0xF2;
static const uint8_t kGoProCompanyIdHi = 0x02;
static const uint8_t kGoProStatusAwakeBit = 1u << 0;
static const uint8_t kGoProAdvertModelAt = 4;

bool goproClassifyManufacturer(const uint8_t *md, uint8_t len);
bool goproAdvertisedAwake(const uint8_t *md, uint8_t len, bool &awake);
bool goproAdvertisedModel(const uint8_t *md, uint8_t len, uint32_t &id);

static const uint8_t kGoProGeneralPayloadMax = 19;

uint8_t goproFrameGeneral(const uint8_t *payload, uint8_t len, uint8_t *out, uint8_t cap);

class GoProReassemblerBase
{
public:
    static const uint16_t kMaxPayload = 1024;
    static const uint16_t kCommandPayload = 128;

    GoProReassemblerBase(const GoProReassemblerBase &) = delete;
    GoProReassemblerBase &operator=(const GoProReassemblerBase &) = delete;

    void reset();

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
    uint16_t need_;
    uint16_t have_;
    uint8_t counter_;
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

static const uint8_t kGoProIdSetShutter = 0x01;
static const uint8_t kGoProIdGetHardwareInfo = 0x3C;
static const uint8_t kGoProIdLoadPresetGroup = 0x3E;
static const uint8_t kGoProIdLoadPreset = 0x40;
static const uint8_t kGoProSettingKeepAlive = 0x5B;
static const uint8_t kGoProIdGetStatuses = 0x13;
static const uint8_t kGoProIdRegisterStatuses = 0x53;
static const uint8_t kGoProIdStatusPush = 0x93;
static const uint8_t kGoProFeatureQuery = 0xF5;
static const uint8_t kGoProActionGetPresetStatus = 0x72;
static const uint8_t kGoProActionPresetStatus = 0xF2;

uint8_t goproBuildSetShutter(bool on, uint8_t *out, uint8_t cap);

static const uint16_t kGoProPresetGroupVideo = 1000;
static const uint16_t kGoProPresetGroupPhoto = 1001;
static const uint16_t kGoProPresetGroupTimelapse = 1002;
uint8_t goproBuildLoadPresetGroup(uint16_t group, uint8_t *out, uint8_t cap);

uint8_t goproBuildLoadPreset(uint32_t presetId, uint8_t *out, uint8_t cap);

uint8_t goproBuildGetPresetStatus(uint8_t *out, uint8_t cap);

struct GoProPhotoPresets
{
    bool haveSingle;
    uint32_t single;
    bool haveBurst;
    uint32_t burst;

    GoProPhotoPresets()
        : haveSingle(false), single(0), haveBurst(false), burst(0) {}
};

bool goproFindPhotoPresets(const uint8_t *msg, uint16_t len, GoProPhotoPresets &out);

uint8_t goproBuildKeepAlive(uint8_t *out, uint8_t cap);

static const uint8_t kGoProSettingSubMode = 239;
uint8_t goproBuildSetSubMode(uint8_t flatMode, uint8_t *out, uint8_t cap);

uint8_t goproBuildGetHardwareInfo(uint8_t *out, uint8_t cap);

bool goproParseHardwareModel(const uint8_t *payload, uint16_t len, uint32_t &modelNumber);

uint8_t goproBuildRegisterStatuses(const uint8_t *ids, uint8_t count, uint8_t *out, uint8_t cap);

uint8_t goproBuildGetStatuses(const uint8_t *ids, uint8_t count, uint8_t *out, uint8_t cap);

static const uint8_t kGoProStatusBusy = 8;
static const uint8_t kGoProStatusEncoding = 10;
static const uint8_t kGoProStatusEncodingSecs = 13;
static const uint8_t kGoProStatusStorage = 33;
static const uint8_t kGoProStatusRemainPhotos = 34;
static const uint8_t kGoProStatusRemainVideo = 35;
static const uint8_t kGoProStatusBatteryPct = 70;
static const uint8_t kGoProStatusReady = 82;
static const uint8_t kGoProStatusFlatmode = 89;
static const uint8_t kGoProStatusPresetGroup = 96;

static const uint32_t kGoProFlatVideo = 12;
static const uint32_t kGoProFlatPhotoSingle = 16;
static const uint32_t kGoProFlatPhoto17 = 17;
static const uint32_t kGoProFlatPhotoNight = 18;
static const uint32_t kGoProFlatPhotoBurst = 19;

bool goproSelectsBySubMode(CameraModel model);

CameraMode goproFlatModeToCameraMode(uint32_t flat);

struct GoProCommandResponse
{
    uint8_t id;
    uint8_t status;
    bool ok() const { return status == 0; }
};
bool goproParseCommandResponse(const uint8_t *payload, uint16_t len, GoProCommandResponse &out);

typedef void (*GoProStatusSink)(void *ctx, uint8_t id, const uint8_t *value, uint8_t len);
bool goproParseStatusValues(const uint8_t *payload, uint16_t len,
                            GoProStatusSink sink, void *ctx);

uint32_t goproReadUint(const uint8_t *value, uint8_t len);
