#pragma once

#include <stdint.h>

#include "MspClient.h"

// The maintenance protocol a host speaks to the bridge through the FC's serial
// passthrough. Fed only bytes no MSP frame claims.
//
//     A5 'C' 'B' 'M'   magic; neither '$' nor '#', so it opens nothing on an FC
//     version          kMaintVersion
//     length           payload bytes, at most kMaintMaxPayload
//     verb             a reply sets kMaintReplyBit
//     payload
//     crc              CRC-8/DVB-S2 over every byte above, magic included
//
// A bad frame is discarded with no reply; the host resends.

static const uint8_t kMaintVersion = 1;
static const uint8_t kMaintMaxPayload = 32;
static const uint8_t kMaintMagic[4] = {0xA5, 'C', 'B', 'M'};
static const uint8_t kMaintHeaderLen = 7; // magic, version, length, verb
static const uint8_t kMaintFrameMax = kMaintHeaderLen + kMaintMaxPayload + 1;
static const uint8_t kMaintReplyBit = 0x80;

// A product image answers PING, GET_INFO and BOOT_SETUP only. It has no
// restart verb, so a cabled host cannot reopen the Setup entry window at will.
enum class MaintVerb : uint8_t
{
    Ping = 0x01,
    GetInfo = 0x02,
    BootSetup = 0x03,
#if defined(CB_MAINT_BENCH)
    Reboot = 0x04,
    BootOther = 0x40, // boot the other OTA slot (the resident receiver firmware)
    // The two-snapshot store; the power cycle between them is the operator's.
    NvsSeed = 0x41,
    NvsVerify = 0x42,
    BleTxPower = 0x43,
    ApBandwidth = 0x44,
    // Leave the store unreadable, or with unreachable control geometry.
    NvsCorrupt = 0x45,
    NvsUnreachable = 0x46,
    CpuClock = 0x47,
    LoopStats = 0x48,
    BondStore = 0x49,
    // Drive the camera through the controls' own actions, without an FC.
    CameraCommand = 0x4A,
    CameraState = 0x4B,
#endif
};

// The status byte a BOOT_* or CAMERA_COMMAND reply carries; a BOOT_* reply is
// sent before anything is done.
enum : uint8_t
{
    kMaintOk = 0,
    // 1 is unassigned: the bench host reads it as UNSUPPORTED.
    kMaintNoOtherSlot = 2, // BOOT_OTHER: no second OTA slot
    kMaintBadImage = 3,    // BOOT_OTHER: the other slot holds no valid app
    kMaintLate = 4,        // BOOT_SETUP: the entry window had closed
    kMaintRefused = 5,     // CAMERA_COMMAND: the camera actions sent nothing
    kMaintBadArgument = 6, // CAMERA_COMMAND: neither a canonical mode nor Record
    kMaintNoCamera = 7,    // CAMERA_*: this image links no camera
};

// GET_INFO's reply: version, flags, the health fields, then whatever the
// handler names itself. An image without the health flag sends the name
// straight after the flags, so a host reads the flag before the name.
static const uint8_t kMaintInfoFlagBench = 0x01;
static const uint8_t kMaintInfoFlagHealth = 0x02;
#if defined(CB_MAINT_BENCH)
static const uint8_t kMaintInfoFlags = kMaintInfoFlagBench | kMaintInfoFlagHealth;
#else
static const uint8_t kMaintInfoFlags = kMaintInfoFlagHealth;
#endif

// The health fields, five bytes, little-endian: the reset reason as the IDF
// numbers it, then the free heap and its lowest since boot, in KB.
struct MaintHealth
{
    uint8_t resetReason;
    uint16_t freeKb;
    uint16_t minFreeKb;
};

#if defined(CB_MAINT_BENCH)
// First reply byte when this image links no BLE or camera, or the IDF
// described no AP.
static const int8_t kBleTxPowerUnread = 126; // 127 is the BLE stack's AUTO
static const uint8_t kApBandwidthUnread = 0;
static const uint8_t kBondStoreUnread = 255;
static const uint8_t kCameraStateUnread = 255;
#endif

// Implemented by the application (src/appMaintenance.cpp, fcLinkService.cpp)
// and by the native suite.

MaintHealth maintHealth();
// Fills GET_INFO's payload after the health fields; returns bytes written.
uint8_t maintInfo(uint8_t *out, uint8_t cap);

// A Setup request like any other; returns the reply's status. Never restarts.
uint8_t maintRequestSetup();

#if defined(CB_MAINT_BENCH)
uint8_t maintPrepareBootOther();

uint8_t maintSeedNvs();
uint8_t maintCorruptNvs();
uint8_t maintUnreachableNvs();
// A pass, a reason and the two generations read back.
uint8_t maintVerifyNvs(uint8_t *out, uint8_t cap);

// Five bytes: the controller's default-type power, the target's power and
// level ordinal, the advertising power and the scan power.
uint8_t maintBleTxPower(uint8_t *out, uint8_t cap);
// Two bytes: width in MHz, and the low byte of the IDF error when no AP.
uint8_t maintApBandwidth(uint8_t *out, uint8_t cap);
// Three bytes, MHz: the core's clock, the target's RUN clock, the build clock.
uint8_t maintCpuClock(uint8_t *out, uint8_t cap);
// Two little-endian uint16: passes in the last whole second, its worst gap
// (ms).
uint8_t maintLoopStats(uint8_t *out, uint8_t cap);
// Six bytes: bonds listed, removals since boot, the last removal's BLE_HS_*
// code, whether a scan was running then, and the resolving list's code (LE16).
uint8_t maintBondStore(uint8_t *out, uint8_t cap);

// Payload: a canonical CameraMode, applied as a Selector region, or
// kMaintCameraRecord as a Trigger press. Answers kMaintOk or kMaintRefused.
static const uint8_t kMaintCameraRecord = 0xFF;
uint8_t maintCameraCommand(uint8_t target);
// Five bytes: model (0 with none), link, state, mode, recording (0, 1,
// unknown).
static const uint8_t kCameraModeUnknown = 0xFF;
static const uint8_t kCameraRecordingUnknown = 2;
uint8_t maintCameraState(uint8_t *out, uint8_t cap);
#endif

// Called after the reply was handed to the port. Does nothing to the FC.
void maintRestart();

class MaintenanceProtocol : public MspOutOfFrameSink
{
public:
    enum class Reject : uint8_t
    {
        None,
        Version,
        Length,
        Verb,
        Crc,
    };

    // False when the port would not take the frame whole.
    typedef bool (*Write)(const uint8_t *data, uint8_t len);

    explicit MaintenanceProtocol(Write write = mspPortWrite)
        : write_(write) { reset(); }

    void reset();

    void feed(uint8_t b) override;

    uint32_t accepted() const { return accepted_; }
    uint32_t rejected() const { return rejected_; }
    Reject lastReject() const { return lastReject_; }

    // Bytes that opened no frame: wrong-baud junk, or an FC not in passthrough.
    uint32_t noise() const { return noise_; }

    // Replies the port would not take whole; the action still happens.
    uint32_t unsent() const { return unsent_; }

private:
    enum class S : uint8_t
    {
        Magic,
        Version,
        Length,
        Verb,
        Payload,
        Crc,
    };

    // -1 for a verb this image does not know.
    static int expectedLength(uint8_t verb);

    void reject(Reject why);
    void dispatch();
    void reply(uint8_t verb, const uint8_t *payload, uint8_t len);

    Write write_;
    S state_;
    uint8_t magicIdx_;
    uint8_t len_;
    uint8_t verb_;
    uint8_t offset_;
    uint8_t crc_;
    uint8_t buf_[kMaintMaxPayload];

    uint32_t accepted_;
    uint32_t rejected_;
    uint32_t noise_;
    uint32_t unsent_;
    Reject lastReject_;
};

// Returns bytes written, or 0 if it would not fit.
uint8_t maintEncode(uint8_t verb, const uint8_t *payload, uint8_t len, uint8_t *out, uint8_t cap);
