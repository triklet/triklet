#pragma once

#include <stdint.h>

// The allowlist: nine reads and the two OSD text writes. Anything unlisted is
// never sent; CI checks no other write, arming or reboot command appears here.
// IDs below 256 are Betaflight's msp_protocol.h, above INAV's
// msp_protocol_v2_inav.h.

enum : uint16_t
{
    MSP_API_VERSION = 1,
    MSP_FC_VARIANT = 2,
    MSP_FC_VERSION = 3,
    MSP_FAILSAFE_CONFIG = 75,
    MSP_STATUS = 101,
    MSP_RC = 105,
    MSP_BOXIDS = 119,

    // Not allowlisted: harnesses only.
    MSP_MODE_RANGES = 34,

    MSP2_INAV_STATUS = 0x2000,

    // The OSD capability probe; an error reply means no
    // USE_PROGRAMMING_FRAMEWORK.
    MSP2_INAV_CUSTOM_OSD_ELEMENTS = 0x2100,

    // Neither touches flash. Never 188 (MSP_SET_OSD_CANVAS), which resets the
    // FC.
    MSP2_SET_TEXT = 0x3007,                     // FC write: Betaflight's OSD text
    MSP2_INAV_SET_CUSTOM_OSD_ELEMENTS = 0x2102, // FC write: INAV's OSD text
};

// The reads, for host harnesses; writes are deliberately absent. A wire policy
// built from `allowlisted` matches the allowlist.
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
    {MSP_BOXIDS, "MSP_BOXIDS", true},
    {MSP_MODE_RANGES, "MSP_MODE_RANGES", false},
    {MSP2_INAV_STATUS, "MSP2_INAV_STATUS", true},
    {MSP2_INAV_CUSTOM_OSD_ELEMENTS, "MSP2_INAV_CUSTOM_OSD_ELEMENTS", true},
};

static const uint8_t kMspReadCount = sizeof(kMspReads) / sizeof(kMspReads[0]);
