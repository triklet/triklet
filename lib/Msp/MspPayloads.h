#pragma once

#include <stdint.h>

static const uint32_t kBfArmingDisabledRxFailsafe = 1UL << 2;

static const uint32_t kInavArmed = 1UL << 2;
static const uint32_t kInavArmingDisabledRcLink = 1UL << 18;

static const uint8_t kBfArmPermanentId = 0;

struct BfStatus
{
    uint32_t armingDisableFlags;

    uint32_t flightModeFlags;

    bool rxFailsafeAsserted() const
    {
        return (armingDisableFlags & kBfArmingDisabledRxFailsafe) != 0;
    }

    bool flightMode(uint8_t bit, bool &set) const
    {
        if (bit >= 32)
        {
            return false;
        }
        set = (flightModeFlags & (1UL << bit)) != 0;
        return true;
    }
};

struct InavStatus
{
    uint32_t armingFlags;

    bool armed() const { return (armingFlags & kInavArmed) != 0; }
    bool rcLinkDisabled() const
    {
        return (armingFlags & kInavArmingDisabledRcLink) != 0;
    }
};

bool mspDecodeBfStatus(const uint8_t *payload, uint8_t len, BfStatus &out);

bool mspDecodeInavStatus(const uint8_t *payload, uint8_t len, InavStatus &out);

bool mspDecodeBoxIdsArmBit(const uint8_t *payload, uint8_t len, uint8_t &armBit);

bool mspDecodeRc(const uint8_t *payload, uint8_t len,
                 uint16_t *values, uint8_t cap, uint8_t &count);

bool mspDecodeFailsafeDelay(const uint8_t *payload, uint8_t len, uint8_t &tenths);

struct RxMap
{
    static const uint8_t kSticks = 4;
    uint8_t source[kSticks];
};

bool mspDecodeRxMap(const uint8_t *payload, uint8_t len, RxMap &out);

bool mspDecodeApiVersion(const uint8_t *payload, uint8_t len,
                         uint8_t &major, uint8_t &minor);

bool mspDecodeFcVariant(const uint8_t *payload, uint8_t len, char fourcc[4]);

bool mspDecodeFcVersion(const uint8_t *payload, uint8_t len,
                        uint8_t &major, uint8_t &minor, uint8_t &patch);

static const uint8_t kBfCustomMsgSubtypeBase = 7;
static const uint8_t kBfCustomMsgSlots = 4;
static const uint8_t kBfCustomMsgChars = 16;

static const uint8_t kInavCustomElements = 8;
static const uint8_t kInavCustomElementChars = 15;
static const uint8_t kInavCustomElementPayload = 28;
static const uint8_t kInavElementTypeNone = 0;
static const uint8_t kInavElementTypeText = 1;
static const uint8_t kInavVisibilityAlways = 0;

uint8_t mspEncodeBfCustomMessage(uint8_t slot, const char *text, uint8_t *out, uint8_t cap);

uint8_t mspEncodeInavCustomElement(uint8_t index, const char *text, uint8_t *out, uint8_t cap);
