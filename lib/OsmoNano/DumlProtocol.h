#pragma once

#include <stdint.h>

#include "CameraMode.h"
#include "DjiAdvert.h"

static const uint8_t kDumlModelNano = 0x19;

static const uint8_t kDumlAdvAwake = 0x02;
static const uint8_t kDumlAdvAsleep = 0x03;

bool dumlClassifyManufacturer(const uint8_t *md, uint8_t len);

bool dumlAdvertisedAwake(const uint8_t *md, uint8_t len, bool &awake);

static const uint8_t kDumlMagic = kDjiDumlMagic;

static const uint8_t kDumlOverhead = 13;

static const uint8_t kDumlSenderApp = 0x02;
static const uint8_t kDumlRecvCamera = 0x01;
static const uint8_t kDumlRecvWifi = 0x07;
static const uint8_t kDumlRecvWake = 0x1C;
static const uint8_t kDumlRecvSession = 0xF0;

static const uint8_t kDumlRequest = 0x40;
static const uint8_t kDumlResponse = 0xC0;

inline bool dumlIsResponse(uint8_t flags)
{
    return (flags & 0x80) != 0;
}

static const uint8_t kDumlSetGeneral = 0x00;
static const uint8_t kDumlIdSessionOpen = 0x2B;
static const uint8_t kDumlIdParamPush = 0x99;
static const uint8_t kDumlSetCamera = 0x02;
static const uint8_t kDumlIdShootPhoto = 0x01;
static const uint8_t kDumlIdRecord = 0x02;
static const uint8_t kDumlIdCamStatus = 0x80;
static const uint8_t kDumlIdSetMode = 0xE1;
static const uint8_t kDumlIdPhotoSubMode = 0xFB;
static const uint8_t kDumlSetPairing = 0x07;
static const uint8_t kDumlIdSetPairingPin = 0x45;
static const uint8_t kDumlIdPairingApproval = 0x46;
static const uint8_t kDumlPairingApproved = 0x01;
static const uint8_t kDumlSetBattery = 0x0D;
static const uint8_t kDumlIdBattery = 0x02;
static const uint8_t kDumlSetWake = 0x53;
static const uint8_t kDumlIdWake = 0x10;

uint8_t dumlCrc8(const uint8_t *data, uint16_t len);
uint16_t dumlCrc16(const uint8_t *data, uint16_t len);
bool dumlSelfTest();

bool dumlBuild(uint8_t cmdSet, uint8_t cmdId, uint8_t flags, uint16_t seq,
               const uint8_t *payload, uint8_t payloadLen, uint8_t receiver,
               uint8_t *out, uint16_t outCap, uint16_t &outLen);

struct DumlFrame
{
    uint8_t sender;
    uint8_t receiver;
    uint16_t seq;
    uint8_t flags;
    uint8_t cmdSet;
    uint8_t cmdId;
    const uint8_t *payload;
    uint16_t payloadLen;
    uint16_t frameLen;
};

enum class DumlParseResult : uint8_t
{
    NoFrame = 0,
    InvalidFrame = 1,
    ValidFrame = 2,
};

DumlParseResult dumlParse(const uint8_t *data, uint16_t len, DumlFrame &f);

bool dumlBuildRecord(bool start, uint16_t seq, uint8_t *out, uint16_t outCap, uint16_t &outLen);
bool dumlBuildShootPhoto(uint16_t seq, uint8_t *out, uint16_t outCap, uint16_t &outLen);
bool dumlBuildSetMode(uint8_t mode, uint16_t seq, uint8_t *out, uint16_t outCap, uint16_t &outLen);
bool dumlBuildWake(uint16_t seq, uint8_t *out, uint16_t outCap, uint16_t &outLen);

static const uint8_t kDumlModeVideo = 0x01;
static const uint8_t kDumlModePhoto = 0x05;

static const uint32_t kDumlBurstDurationMs = 3000;
static const uint8_t kDumlBurstCount = 9;
bool dumlBuildPhotoSubMode(bool burst, uint16_t seq, uint8_t *out, uint16_t outCap,
                           uint16_t &outLen);

enum class DumlPhotoSubMode : uint8_t
{
    Unknown,
    Single,
    Burst,
};

static const uint8_t kDumlPhotoStateIdle = 0;
static const uint8_t kDumlPhotoStateSingle = 1;
static const uint8_t kDumlPhotoStateMultiple = 2;
bool dumlCamStatusPhotoState(const uint8_t *payload, uint16_t len, uint8_t &state);

CameraMode dumlModeToCameraMode(uint8_t dial, DumlPhotoSubMode sub);

static const char kDumlIdentifierPrefix[] = "triklet-";
static const uint8_t kDumlIdentifierChars = sizeof(kDumlIdentifierPrefix) - 1 + 12;
bool dumlBridgeIdentifier(const uint8_t *addr, char *out, uint8_t cap);

bool dumlBuildSessionOpen(uint16_t seq, uint8_t *out, uint16_t outCap, uint16_t &outLen);
bool dumlBuildSetPairingPin(const char *identifier, const char *token, uint16_t seq,
                            uint8_t *out, uint16_t outCap, uint16_t &outLen);
bool dumlBuildPairingApproval(uint16_t seq, uint8_t *out, uint16_t outCap, uint16_t &outLen);

enum class DumlPairingStatus : uint8_t
{
    AlreadyPaired = 1,
    ApprovalRequired = 2,
};

bool dumlPairingStatus(const uint8_t *payload, uint16_t len, DumlPairingStatus &s);

bool dumlPairingApproved(const uint8_t *payload, uint16_t len);

static const uint8_t kDumlStateRecordingBit = 1u << 7;
static const uint8_t kDumlStateFinalisingBit = 1u << 6;
static const uint8_t kDumlStateIdle = 0x01;
static const uint8_t kDumlStateRecording = 0x81;
static const uint8_t kDumlStateFinalising = 0xC1;

bool dumlCamStatusRecording(const uint8_t *payload, uint16_t len, bool &recording);
bool dumlCamStatusFinalising(const uint8_t *payload, uint16_t len, bool &finalising);
bool dumlCamStatusElapsed(const uint8_t *payload, uint16_t len, uint16_t &seconds);

bool dumlCamStatusRemainingPhotos(const uint8_t *payload, uint16_t len, uint16_t &photos);
bool dumlCamStatusRemainingVideoSeconds(const uint8_t *payload, uint16_t len,
                                        uint16_t &seconds);
bool dumlCamStatusMode(const uint8_t *payload, uint16_t len, uint8_t &mode);

bool dumlBatteryPercent(const uint8_t *payload, uint16_t len, uint8_t &percent);

static const uint16_t kDumlParamHeader = 15;
static const uint16_t kDumlParamGap = 6;

struct DumlParam
{
    uint32_t index;
    const char *name;
    uint16_t nameLen;
    const uint8_t *value;
    uint16_t valueLen;
};

bool dumlParseParam(const uint8_t *payload, uint16_t len, DumlParam &p);
bool dumlParamNameIs(const DumlParam &p, const char *name);

struct DumlCamMode
{
    uint8_t mode;
    uint8_t subState;
};

bool dumlParamCamMode(const DumlParam &p, DumlCamMode &m);

struct DumlCamStorage
{
    uint32_t cameraFreeMib;
    uint32_t remainingPhotos;
    uint16_t videoSeconds;
};

bool dumlParamCamStorage(const DumlParam &p, DumlCamStorage &s);
