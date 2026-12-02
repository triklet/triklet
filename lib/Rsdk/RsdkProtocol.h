#pragma once

#include <stdint.h>

#include "CameraMode.h"

// DJI's R-SDK over BLE, the byte layer: bytes in and bytes out, no BLE, no
// allocation, no clock.

// ---- framing ---------------------------------------------------------------
//
// 18 bytes of overhead around the payload: the start byte, a 10-bit length
// (little-endian, version bits 0), the command type, an encryption byte of 0,
// three reserved bytes, a little-endian sequence number, a CRC-16 over those
// ten bytes, the command set and id, the payload, and a CRC-32 over everything
// before it. Both CRCs are reflected and seeded by the protocol.

static const uint8_t kRsdkMagic = 0xAA;
static const uint8_t kRsdkOverhead = 18;

// A reply or acknowledgement carries bit 5; a push carries neither bit.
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
    const uint8_t *payload; // points into the caller's buffer
    uint16_t payloadLen;
    uint16_t frameLen; // the declared length; advance by it when two frames share a packet

    bool response() const { return (type & kRsdkTypeAck) != 0; }
};

// A frame that fails either CRC yields no payload.
enum class RsdkParseResult : uint8_t
{
    NoFrame = 0,
    InvalidFrame = 1,
    ValidFrame = 2,
};

RsdkParseResult rsdkParse(const uint8_t *data, uint16_t len, RsdkFrame &f);

// ---- the command vocabulary -------------------------------------------------

static const uint8_t kRsdkSetGeneral = 0x00;
static const uint8_t kRsdkIdKeyReport = 0x11; // a key of the camera's own, pressed
static const uint8_t kRsdkIdConnect = 0x19;   // the connection request, both ways
static const uint8_t kRsdkSetCamera = 0x1D;
static const uint8_t kRsdkIdStatus = 0x02; // the camera's status push
static const uint8_t kRsdkIdRecord = 0x03; // record control; also the id every camera reply carries
static const uint8_t kRsdkIdSetMode = 0x04;
static const uint8_t kRsdkIdSubscribe = 0x05; // ask for the status push

// ---- the connection request ---------------------------------------
//
// A device id and address derived from the board's address. A bind asks the
// camera to prompt its owner (mode 1), a reconnect does not (0). The camera
// answers, then sends its own request carrying the verdict (mode 2, data 0 =
// allowed), acknowledged on its sequence number. Its device id names its model.
static const uint8_t kRsdkVerifyNone = 0;
static const uint8_t kRsdkVerifyPrompt = 1;
static const uint8_t kRsdkVerifyVerdict = 2;

uint32_t rsdkBridgeDeviceId(const uint8_t addr[6]);
bool rsdkBuildConnectRequest(uint32_t deviceId, const uint8_t addr[6], uint8_t verifyMode, uint16_t verifyData,
                             uint16_t seq, uint8_t *out, uint16_t outCap, uint16_t &outLen);
bool rsdkBuildConnectAck(uint32_t deviceId, uint16_t seq, uint8_t *out, uint16_t outCap, uint16_t &outLen);
bool rsdkConnectReply(const uint8_t *payload, uint16_t len, uint32_t &cameraId, uint8_t &ret);
bool rsdkConnectVerdict(const uint8_t *payload, uint16_t len, uint32_t &cameraId, bool &allowed);

// ---- commands
// ----------------------------------------------------------------
//
// Replies all carry the record id, so they are matched by sequence number; the
// first payload byte is 0 for success. A still is a short press of Record.
static const uint8_t kRsdkKeyRecord = 0x01;

bool rsdkBuildSubscribe(uint16_t seq, uint8_t *out, uint16_t outCap, uint16_t &outLen);
bool rsdkBuildRecord(bool start, uint16_t seq, uint8_t *out, uint16_t outCap, uint16_t &outLen);
bool rsdkBuildSetMode(CameraMode mode, uint16_t seq, uint8_t *out, uint16_t outCap, uint16_t &outLen);
bool rsdkBuildKeyPress(uint8_t key, uint16_t seq, uint8_t *out, uint16_t outCap, uint16_t &outLen);
bool rsdkReplyOk(const uint8_t *payload, uint16_t len);

// ---- the status push
// ---------------------------------------------------------
//
// About every 0.6 s and on every change, once subscribed. The idle capacity
// unit reads zero.
static const uint8_t kRsdkModeVideo = 0x01;
static const uint8_t kRsdkModePhoto = 0x05;
static const uint8_t kRsdkStatusShooting = 0x03; // recording, or the seconds after a still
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

// ---- the wake broadcast ---------------------------------------------
//
// A sleeping camera does not advertise; it wakes on one field of "WKP" and its
// own address, LSB first, sent from the address that bound it.
static const uint8_t kRsdkWakeAdvertBytes = 11;
uint8_t rsdkWakeAdvert(const uint8_t camera[6], uint8_t *out);
