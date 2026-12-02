#pragma once

#include <stdint.h>

#include "CameraMode.h"
#include "DjiAdvert.h"

// DJI DUML over BLE, the byte layer, as observed on an Osmo Nano (firmware
// 01.01.2751). No BLE, allocation or clock; NanoDriver wraps it in NimBLE.
// Only offsets checked against a capture are decoded; anything else is absent.
//
// The only characteristic a driver writes is fff5. fff3 is not named: it
// acknowledges writes and discards them.

// ---- the advertisement ------------------------------------------------------

// The Nano advertises a public address. Identification needs both this model
// byte and kDjiServiceUuid16.
static const uint8_t kDumlModelNano = 0x19; // payload byte 0

static const uint8_t kDumlAdvAwake = 0x02; // manufacturer data, last byte
static const uint8_t kDumlAdvAsleep = 0x03;

bool dumlClassifyManufacturer(const uint8_t *md, uint8_t len);

// Discovery only; the caller classifies first. False if no state byte.
bool dumlAdvertisedAwake(const uint8_t *md, uint8_t len, bool &awake);

// ---- framing ---------------------------------------------------------------

static const uint8_t kDumlMagic = kDjiDumlMagic;

//   magic | len:10 ver:6 | crc8 | sender | receiver | seq u16-BE | flags
//   | cmdSet | cmdId | payload | crc16 u16-LE
// One frame per notification.
static const uint8_t kDumlOverhead = 13;

// The receiver is per command. A command sent to the wrong role is silently
// ignored, which looks the same as an unimplemented one.
static const uint8_t kDumlSenderApp = 0x02;
static const uint8_t kDumlRecvCamera = 0x01;  // record, mode
static const uint8_t kDumlRecvWifi = 0x07;    // pairing
static const uint8_t kDumlRecvWake = 0x1C;    // wake
static const uint8_t kDumlRecvSession = 0xF0; // session open

static const uint8_t kDumlRequest = 0x40;
static const uint8_t kDumlResponse = 0xC0;

// Bit 7. Keeps a camera-originated request on one of our ids from closing a
// command nothing answered.
inline bool dumlIsResponse(uint8_t flags)
{
    return (flags & 0x80) != 0;
}

// Shared by the builders and the driver's notification filter.
static const uint8_t kDumlSetGeneral = 0x00; // session open, parameter push
static const uint8_t kDumlIdSessionOpen = 0x2B;
static const uint8_t kDumlIdParamPush = 0x99;
static const uint8_t kDumlSetCamera = 0x02;
static const uint8_t kDumlIdShootPhoto = 0x01; // one still
static const uint8_t kDumlIdRecord = 0x02;     // start/stop a clip
static const uint8_t kDumlIdCamStatus = 0x80;
static const uint8_t kDumlIdSetMode = 0xE1;
static const uint8_t kDumlIdPhotoSubMode = 0xFB; // single / time-limited burst
static const uint8_t kDumlSetPairing = 0x07;
static const uint8_t kDumlIdSetPairingPin = 0x45;
static const uint8_t kDumlIdPairingApproval = 0x46;
static const uint8_t kDumlSetBattery = 0x0D;
static const uint8_t kDumlIdBattery = 0x02;
static const uint8_t kDumlSetWake = 0x53;
static const uint8_t kDumlIdWake = 0x10;

// Both CRCs are reflected with a non-zero protocol seed. dumlSelfTest() checks
// them against an independently captured frame.
uint8_t dumlCrc8(const uint8_t *data, uint16_t len);
uint16_t dumlCrc16(const uint8_t *data, uint16_t len);
bool dumlSelfTest();

// False, `out` untouched, if the frame would not fit.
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
    const uint8_t *payload; // points into the caller's buffer
    uint16_t payloadLen;
    uint16_t frameLen; // the declared length; advance by it when two frames share a packet
};

// A frame failing either CRC clears `f`, so corrupt bytes cannot be consumed.
enum class DumlParseResult : uint8_t
{
    NoFrame = 0,      // no magic, too short, or declares more than arrived
    InvalidFrame = 1, // framed, and a CRC failed: `f` carries nothing
    ValidFrame = 2,   // both CRCs pass: `f` is filled
};

DumlParseResult dumlParse(const uint8_t *data, uint16_t len, DumlFrame &f);

// ---- commands ---------------------------------------------------------------

bool dumlBuildRecord(bool start, uint16_t seq, uint8_t *out, uint16_t outCap, uint16_t &outLen);
bool dumlBuildShootPhoto(uint16_t seq, uint8_t *out, uint16_t outCap, uint16_t &outLen);
bool dumlBuildSetMode(uint8_t mode, uint16_t seq, uint8_t *out, uint16_t outCap, uint16_t &outLen);
bool dumlBuildWake(uint16_t seq, uint8_t *out, uint16_t outCap, uint16_t &outLen);

// The codes 0x02/0xE1 takes and cam_status reports.
static const uint8_t kDumlModeVideo = 0x01;
static const uint8_t kDumlModePhoto = 0x05;

// ---- 0x02/0xFB the photo sub-mode ------------------

// Burst is a sub-mode of Photo, set with its parameters in one frame:
// `01 05 00 <duration ms u32-LE> <count u8>`; single is
// `01 05 00 00 00 00 00 01`. There is no read form (`00 05 00` answers `e3`),
// so the driver sends a fixed per-model burst, one rung of the camera's ladder.
static const uint32_t kDumlBurstDurationMs = 3000;
static const uint8_t kDumlBurstCount = 9;
bool dumlBuildPhotoSubMode(bool burst, uint16_t seq, uint8_t *out, uint16_t outCap,
                           uint16_t &outLen);

// Not readable while idle: known from the acknowledged set, or from
// cam_status photo_state (u32-LE @0, mask 0x0038) during a capture.
enum class DumlPhotoSubMode : uint8_t
{
    Unknown, // nothing set on this connection and nothing captured yet
    Single,
    Burst,
};

static const uint8_t kDumlPhotoStateIdle = 0;
static const uint8_t kDumlPhotoStateSingle = 1;
static const uint8_t kDumlPhotoStateMultiple = 2;
bool dumlCamStatusPhotoState(const uint8_t *payload, uint16_t len, uint8_t &state);

// Photo reads Burst only when the sub-mode is known to be burst (Unknown reads
// Photo); any dial code other than Video and Photo is Other.
CameraMode dumlModeToCameraMode(uint8_t dial, DumlPhotoSubMode sub);

// ---- opening a session -----------------------------------------------------
//
//   0x00/0x2B [04 00]    -> 0xF0  session open; not required for the stream.
//   0x07/0x45 [id][tok]  -> 0x07  SetPairingPIN, each string u8-length prefixed;
//                                 required before the stream opens.
//   0x07/0x46 [00]       -> 0x07  approval acknowledgement, response flags, sent
//                                 once after the owner approves on the camera.
//                                 The camera stores the pairing.

// The prefix and the board's address in 12 hex digits. Stable per board for
// life: the camera stores it, and a changed one reads as a second bridge.
// `addr` is in the stack's little-endian order; the text prints it most
// significant octet first.
static const char kDumlIdentifierPrefix[] = "triklet-";
static const uint8_t kDumlIdentifierChars = sizeof(kDumlIdentifierPrefix) - 1 + 12;
bool dumlBridgeIdentifier(const uint8_t *addr, char *out, uint8_t cap);

bool dumlBuildSessionOpen(uint16_t seq, uint8_t *out, uint16_t outCap, uint16_t &outLen);
bool dumlBuildSetPairingPin(const char *identifier, const char *token, uint16_t seq,
                            uint8_t *out, uint16_t outCap, uint16_t &outLen);
bool dumlBuildPairingApproval(uint16_t seq, uint8_t *out, uint16_t outCap, uint16_t &outLen);

// 0x07/0x45's reply; any other code is refused.
enum class DumlPairingStatus : uint8_t
{
    AlreadyPaired = 1,    // 00 01: the camera knows this identifier; no prompt
    ApprovalRequired = 2, // 00 02: the camera is showing a prompt
};

bool dumlPairingStatus(const uint8_t *payload, uint16_t len, DumlPairingStatus &s);

// ---- 0x02/0x80 camera status -----------------------------------------------
//
//     @0   u8      state: bit 7 recording, bit 6 finalising
//     @13  u16-LE  remaining photos (filled in Photo mode only, else zero)
//     @17  u16-LE  remaining video seconds (filled in Video mode only, else zero)
//     @29  u16-LE  elapsed recording seconds
//     @57  u8      mode, in the 0x02/0xE1 codes
//
// 0xC1 (finalising) keeps bit 7 set for ~0.5 s after a stop while elapsed is
// already zero, so a timer must check both bits.
//
// This is the only source of mode and capacity: Subscribe Param answers `e0`.
// @13 wraps above 65535 (@15/@16 always read zero, so u32 is unproven).
// @4 also moves with the mode but is not the mode code.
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

// ---- 0x0D/0x02 battery -----------------------------------------------------

// Byte 20 is charge percent; the other fields are not decoded.
bool dumlBatteryPercent(const uint8_t *payload, uint16_t len, uint8_t &percent);

// ---- 0x00/0x99 the parameter push ------------------------------------------
//
// A paired camera pushes named parameters at about 55 Hz:
//
//   02 06 00 00 | idx u32-LE | 00 00 00 | total u16-LE | nlen u16-LE
//   | name | 00 x6 | vlen u16-LE | value
static const uint16_t kDumlParamHeader = 15; // magic 4 + idx 4 + gap 3 + total 2 + nlen 2
static const uint16_t kDumlParamGap = 6;     // the 00 x6 between name and vlen

struct DumlParam
{
    uint32_t index;
    const char *name; // not null-terminated; use nameLen
    uint16_t nameLen;
    const uint8_t *value;
    uint16_t valueLen;
};

bool dumlParseParam(const uint8_t *payload, uint16_t len, DumlParam &p);
bool dumlParamNameIs(const DumlParam &p, const char *name);

// cam_mode: byte 3 changes one frame before byte 4 on a mode change; byte 4
// settles on the commanded code.
struct DumlCamMode
{
    uint8_t mode;     // byte 4 -- the dial, and what 0x02/0xE1 sets
    uint8_t subState; // byte 3 -- leads the transition by one frame
};

bool dumlParamCamMode(const DumlParam &p, DumlCamMode &m);

// cam_storage. @6/@10 is a docked Vision Dock's card: not decoded and never
// added in. @24 looks like a total but is unverified, so not exposed. @32
// follows the photo format (JPEG vs JPEG+RAW).
struct DumlCamStorage
{
    uint32_t cameraFreeMib;   // @28 u32-LE, MiB free on the camera's own store
    uint32_t remainingPhotos; // @32 u32-LE, a count
    uint16_t videoSeconds;    // @36 u16-LE, seconds of video
};

bool dumlParamCamStorage(const DumlParam &p, DumlCamStorage &s);
