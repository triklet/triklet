#pragma once

#include <stdint.h>

// Decoders return false rather than guess; encoders return 0 rather than
// truncate.

// Betaflight's RX-invalid guard, which freezes control.
static const uint32_t kBfArmingDisabledRxFailsafe = 1UL << 2;

// INAV qualifies with ARMED and ARMING_DISABLED_RC_LINK both clear.
static const uint32_t kInavArmed = 1UL << 2;
static const uint32_t kInavArmingDisabledRcLink = 1UL << 18;

// ARM's position among MSP_BOXIDS' active boxes is its flightModeFlags bit;
// looked up, never assumed.
static const uint8_t kBfArmPermanentId = 0;

struct BfStatus
{
    uint32_t armingDisableFlags;

    // Read only for the arming reading, at the ARM bit MSP_BOXIDS located.
    uint32_t flightModeFlags;

    bool rxFailsafeAsserted() const
    {
        return (armingDisableFlags & kBfArmingDisabledRxFailsafe) != 0;
    }

    // MSP_STATUS carries only the first 32 bits, at offset 6.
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

// The flags are not at a fixed offset: a count byte at 15 shifts what follows.
bool mspDecodeBfStatus(const uint8_t *payload, uint8_t len, BfStatus &out);

// Fixed offset: nothing variable precedes the word.
bool mspDecodeInavStatus(const uint8_t *payload, uint8_t len, InavStatus &out);

// One permanent ID per active box, in status-bit order; answers the position
// of ID 0. False when ARM is not active.
bool mspDecodeBoxIdsArmBit(const uint8_t *payload, uint8_t len, uint8_t &armBit);

// Channel count is length / 2.
bool mspDecodeRc(const uint8_t *payload, uint8_t len,
                 uint16_t *values, uint8_t cap, uint8_t &count);

// MSP_FAILSAFE_CONFIG's first byte, in tenths of a second.
bool mspDecodeFailsafeDelay(const uint8_t *payload, uint8_t len, uint8_t &tenths);

// Identification's answers; each is refused when too short.

// MSP_PROTOCOL_VERSION leads, so the API major is the second byte.
bool mspDecodeApiVersion(const uint8_t *payload, uint8_t len,
                         uint8_t &major, uint8_t &minor);

bool mspDecodeFcVariant(const uint8_t *payload, uint8_t len, char fourcc[4]);

// Three bytes; Betaflight appends a string, so longer is tolerated.
bool mspDecodeFcVersion(const uint8_t *payload, uint8_t len,
                        uint8_t &major, uint8_t &minor, uint8_t &patch);

// MSP2_SET_TEXT's custom-message subtypes and slots.
static const uint8_t kBfCustomMsgSubtypeBase = 7; // MSP2TEXT_CUSTOM_MSG_0
static const uint8_t kBfCustomMsgSlots = 4;       // OSD_CUSTOM_MSG_COUNT
static const uint8_t kBfCustomMsgChars = 16;      // MAX_NAME_LENGTH

// INAV rejects an element that is not exactly 28 bytes.
static const uint8_t kInavCustomElements = 8;      // MAX_CUSTOM_ELEMENTS
static const uint8_t kInavCustomElementChars = 15; // OSD_CUSTOM_ELEMENT_TEXT_SIZE - 1
static const uint8_t kInavCustomElementPayload = 28;
static const uint8_t kInavElementTypeNone = 0;  // CUSTOM_ELEMENT_TYPE_NONE
static const uint8_t kInavElementTypeText = 1;  // CUSTOM_ELEMENT_TYPE_TEXT
static const uint8_t kInavVisibilityAlways = 0; // CUSTOM_ELEMENT_VISIBILITY_ALWAYS

// [subtype u8][length u8][chars], unpadded; the FC stores the length sent. A
// blank text is sent as one space, since a leading 0 draws Betaflight's
// placeholder. 0 for an unknown slot or a text too long.
uint8_t mspEncodeBfCustomMessage(uint8_t slot, const char *text, uint8_t *out, uint8_t cap);

// Index, three parts (text, none, none), visibility always, 15 characters
// space-padded. Returns 28, or 0 for an unknown index or a text over 15.
uint8_t mspEncodeInavCustomElement(uint8_t index, const char *text, uint8_t *out, uint8_t cap);
