#pragma once

#include <stdint.h>

enum : uint16_t
{
    MSP_API_VERSION = 1,
    MSP_FC_VARIANT = 2,
    MSP_FC_VERSION = 3,
    MSP_RX_MAP = 64,
    MSP_FAILSAFE_CONFIG = 75,
    MSP_STATUS = 101,
    MSP_RC = 105,
    MSP_BOXIDS = 119,

    MSP_MODE_RANGES = 34,

    MSP2_INAV_STATUS = 0x2000,

    MSP2_INAV_CUSTOM_OSD_ELEMENTS = 0x2100,

    MSP2_SET_TEXT = 0x3007,                     // FC write: Betaflight's OSD text
    MSP2_INAV_SET_CUSTOM_OSD_ELEMENTS = 0x2102, // FC write: INAV's OSD text
};

struct MspRead
{
    uint16_t id;
    const char *name;
    bool allowlisted;
};

static const MspRead kMspReads[] = {
    {MSP_STATUS, "MSP_STATUS", true},
    {MSP_RC, "MSP_RC", true},
    {MSP_API_VERSION, "MSP_API_VERSION", true},
    {MSP_FC_VARIANT, "MSP_FC_VARIANT", true},
    {MSP_FC_VERSION, "MSP_FC_VERSION", true},
    {MSP_FAILSAFE_CONFIG, "MSP_FAILSAFE_CONFIG", true},
    {MSP_RX_MAP, "MSP_RX_MAP", true},
    {MSP_BOXIDS, "MSP_BOXIDS", true},
    {MSP_MODE_RANGES, "MSP_MODE_RANGES", false},
    {MSP2_INAV_STATUS, "MSP2_INAV_STATUS", true},
    {MSP2_INAV_CUSTOM_OSD_ELEMENTS, "MSP2_INAV_CUSTOM_OSD_ELEMENTS", true},
};

static const uint8_t kMspReadCount = sizeof(kMspReads) / sizeof(kMspReads[0]);
