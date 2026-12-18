#pragma once

#include <stdint.h>

#include "CameraMode.h"

static const uint8_t kRsdkMagic = 0xAA;
static const uint8_t kRsdkOverhead = 18;

static const uint8_t kRsdkTypeCommand = 0x02;
static const uint8_t kRsdkTypeAck = 0x20;

uint16_t rsdkCrc16(const uint8_t *data, uint16_t len);
uint32_t rsdkCrc32(const uint8_t *data, uint16_t len);
bool rsdkSelfTest();

bool rsdkBuild(uint8_t type, uint16_t seq, uint8_t cmdSet, uint8_t cmdId, const uint8_t *payload,
               uint8_t payloadLen, uint8_t *out, uint16_t outCap, uint16_t &outLen);

struct RsdkFrame
{
    uint8_t type;
    uint16_t seq;
    uint8_t cmdSet;
    uint8_t cmdId;
    const uint8_t *payload;
    uint16_t payloadLen;
    uint16_t frameLen;

    bool response() const { return (type & kRsdkTypeAck) != 0; }
};

enum class RsdkParseResult : uint8_t
{
    NoFrame = 0,
    InvalidFrame = 1,
    ValidFrame = 2,
};

RsdkParseResult rsdkParse(const uint8_t *data, uint16_t len, RsdkFrame &f);

static const uint8_t kRsdkSetGeneral = 0x00;
static const uint8_t kRsdkIdKeyReport = 0x11;
static const uint8_t kRsdkIdConnect = 0x19;
static const uint8_t kRsdkSetCamera = 0x1D;
static const uint8_t kRsdkIdStatus = 0x02;
static const uint8_t kRsdkIdRecord = 0x03;
static const uint8_t kRsdkIdSetMode = 0x04;
static const uint8_t kRsdkIdSubscribe = 0x05;

static const uint8_t kRsdkVerifyNone = 0;
static const uint8_t kRsdkVerifyPrompt = 1;
static const uint8_t kRsdkVerifyVerdict = 2;

uint32_t rsdkBridgeDeviceId(const uint8_t addr[6]);
bool rsdkBuildConnectRequest(uint32_t deviceId, const uint8_t addr[6], uint8_t verifyMode, uint16_t verifyData,
                             uint16_t seq, uint8_t *out, uint16_t outCap, uint16_t &outLen);
bool rsdkBuildConnectAck(uint32_t deviceId, uint16_t seq, uint8_t *out, uint16_t outCap, uint16_t &outLen);
bool rsdkConnectReply(const uint8_t *payload, uint16_t len, uint32_t &cameraId, uint8_t &ret);
bool rsdkConnectVerdict(const uint8_t *payload, uint16_t len, uint32_t &cameraId, bool &allowed);

static const uint8_t kRsdkKeyRecord = 0x01;

bool rsdkBuildSubscribe(uint16_t seq, uint8_t *out, uint16_t outCap, uint16_t &outLen);
bool rsdkBuildRecord(bool start, uint16_t seq, uint8_t *out, uint16_t outCap, uint16_t &outLen);
bool rsdkBuildSetMode(CameraMode mode, uint16_t seq, uint8_t *out, uint16_t outCap, uint16_t &outLen);
bool rsdkBuildKeyPress(uint8_t key, uint16_t seq, uint8_t *out, uint16_t outCap, uint16_t &outLen);
bool rsdkReplyOk(const uint8_t *payload, uint16_t len);

static const uint8_t kRsdkModeVideo = 0x01;
static const uint8_t kRsdkModePhoto = 0x05;
static const uint8_t kRsdkStatusShooting = 0x03;
static const uint8_t kRsdkPowerAsleep = 3;
static const uint8_t kRsdkStatusMin = 38;

struct RsdkStatus
{
    uint8_t mode;
    uint8_t status;
    uint16_t recordSeconds;
    uint32_t remainingPhotos;
    uint32_t remainingSeconds;
    uint8_t powerMode;
    uint8_t battery;
};

bool rsdkParseStatus(const uint8_t *payload, uint16_t len, RsdkStatus &s);
CameraMode rsdkModeToCameraMode(uint8_t mode);

static const uint8_t kRsdkWakeAdvertBytes = 11;
uint8_t rsdkWakeAdvert(const uint8_t camera[6], uint8_t *out);
