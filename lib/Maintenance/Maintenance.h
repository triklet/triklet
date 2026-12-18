#pragma once

#include <stdint.h>

#include "MspClient.h"

static const uint8_t kMaintVersion = 1;
static const uint8_t kMaintMaxPayload = 32;
static const uint8_t kMaintMagic[4] = {0xA5, 'C', 'B', 'M'};
static const uint8_t kMaintHeaderLen = 7;
static const uint8_t kMaintFrameMax = kMaintHeaderLen + kMaintMaxPayload + 1;
static const uint8_t kMaintReplyBit = 0x80;

enum class MaintVerb : uint8_t
{
    Ping = 0x01,
    GetInfo = 0x02,
    BootSetup = 0x03,
#if defined(CB_MAINT_BENCH)
    Reboot = 0x04,
    BootOther = 0x40,
    NvsSeed = 0x41,
    NvsVerify = 0x42,
    BleTxPower = 0x43,
    ApBandwidth = 0x44,
    NvsCorrupt = 0x45,
    NvsUnreachable = 0x46,
    CpuClock = 0x47,
    LoopStats = 0x48,
    BondStore = 0x49,
    CameraCommand = 0x4A,
    CameraState = 0x4B,
#endif
};

enum : uint8_t
{
    kMaintOk = 0,
    kMaintNoOtherSlot = 2,
    kMaintBadImage = 3,
    kMaintLate = 4,
    kMaintRefused = 5,
    kMaintBadArgument = 6,
    kMaintNoCamera = 7,
};

static const uint8_t kMaintInfoFlagBench = 0x01;
static const uint8_t kMaintInfoFlagHealth = 0x02;
#if defined(CB_MAINT_BENCH)
static const uint8_t kMaintInfoFlags = kMaintInfoFlagBench | kMaintInfoFlagHealth;
#else
static const uint8_t kMaintInfoFlags = kMaintInfoFlagHealth;
#endif

struct MaintHealth
{
    uint8_t resetReason;
    uint16_t freeKb;
    uint16_t minFreeKb;
};

#if defined(CB_MAINT_BENCH)
static const int8_t kBleTxPowerUnread = 126;
static const uint8_t kApBandwidthUnread = 0;
static const uint8_t kBondStoreUnread = 255;
static const uint8_t kCameraStateUnread = 255;
#endif

MaintHealth maintHealth();
uint8_t maintInfo(uint8_t *out, uint8_t cap);

uint8_t maintRequestSetup();

#if defined(CB_MAINT_BENCH)
uint8_t maintPrepareBootOther();

uint8_t maintSeedNvs();
uint8_t maintCorruptNvs();
uint8_t maintUnreachableNvs();
uint8_t maintVerifyNvs(uint8_t *out, uint8_t cap);

uint8_t maintBleTxPower(uint8_t *out, uint8_t cap);
uint8_t maintApBandwidth(uint8_t *out, uint8_t cap);
uint8_t maintCpuClock(uint8_t *out, uint8_t cap);
uint8_t maintLoopStats(uint8_t *out, uint8_t cap);
uint8_t maintBondStore(uint8_t *out, uint8_t cap);

static const uint8_t kMaintCameraRecord = 0xFF;
uint8_t maintCameraCommand(uint8_t target);
static const uint8_t kCameraModeUnknown = 0xFF;
static const uint8_t kCameraRecordingUnknown = 2;
uint8_t maintCameraState(uint8_t *out, uint8_t cap);
#endif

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

    typedef bool (*Write)(const uint8_t *data, uint8_t len);

    explicit MaintenanceProtocol(Write write = mspPortWrite)
        : write_(write) { reset(); }

    void reset();

    void feed(uint8_t b) override;

    uint32_t accepted() const { return accepted_; }
    uint32_t rejected() const { return rejected_; }
    Reject lastReject() const { return lastReject_; }

    uint32_t noise() const { return noise_; }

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

uint8_t maintEncode(uint8_t verb, const uint8_t *payload, uint8_t len, uint8_t *out, uint8_t cap);
