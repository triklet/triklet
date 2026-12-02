#include "MspPayloads.h"

#include "MspCodec.h"

// The codec's payload bound exists for these two and no other write.
static_assert(kInavCustomElementPayload <= kMspMaxWritePayload,
              "the INAV element must fit the codec's payload bound");
static_assert(2 + kBfCustomMsgChars <= kMspMaxWritePayload,
              "the Betaflight message must fit the codec's payload bound");

namespace
{

uint16_t u16le(const uint8_t *p)
{
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

uint32_t u32le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

// Everything Betaflight writes before the extended-flag count byte.
const uint8_t kBfFlagCountOffset = 15;

} // namespace

bool mspDecodeBfStatus(const uint8_t *payload, uint8_t len, BfStatus &out)
{
    if (len <= kBfFlagCountOffset)
    {
        return false;
    }

    // The payload's own statement of how far the rest has moved, so it is read
    // and followed rather than bounded by a build-time guess.
    const uint8_t extra = payload[kBfFlagCountOffset];
    const uint16_t flagsAt = (uint16_t)(kBfFlagCountOffset + 1 + extra + 1);
    if ((uint16_t)len < flagsAt + 4)
    {
        return false;
    }

    out.flightModeFlags = u32le(payload + 6);
    out.armingDisableFlags = u32le(payload + flagsAt);
    return true;
}

bool mspDecodeInavStatus(const uint8_t *payload, uint8_t len, InavStatus &out)
{
    if (len < 13)
    {
        return false;
    }
    out.armingFlags = u32le(payload + 9);
    return true;
}

bool mspDecodeBoxIdsArmBit(const uint8_t *payload, uint8_t len, uint8_t &armBit)
{
    for (uint8_t i = 0; i < len; i++)
    {
        if (payload[i] == kBfArmPermanentId)
        {
            armBit = i;
            return true;
        }
    }
    return false;
}

bool mspDecodeRc(const uint8_t *payload, uint8_t len,
                 uint16_t *values, uint8_t cap, uint8_t &count)
{
    // An odd length is a frame this decoder does not understand, not a frame
    // with a spare byte: reading it would silently shift every channel.
    if (len == 0 || (len % 2) != 0)
    {
        count = 0;
        return false;
    }

    const uint8_t n = (uint8_t)(len / 2);
    count = n < cap ? n : cap;
    for (uint8_t i = 0; i < count; i++)
    {
        values[i] = u16le(payload + i * 2);
    }
    return true;
}

bool mspDecodeFailsafeDelay(const uint8_t *payload, uint8_t len, uint8_t &tenths)
{
    if (len < 1)
    {
        return false;
    }
    tenths = payload[0];
    return true;
}

bool mspDecodeApiVersion(const uint8_t *payload, uint8_t len,
                         uint8_t &major, uint8_t &minor)
{
    if (len < 3)
    {
        return false;
    }
    major = payload[1];
    minor = payload[2];
    return true;
}

bool mspDecodeFcVariant(const uint8_t *payload, uint8_t len, char fourcc[4])
{
    if (len < 4)
    {
        return false;
    }
    for (uint8_t i = 0; i < 4; i++)
    {
        fourcc[i] = (char)payload[i];
    }
    return true;
}

bool mspDecodeFcVersion(const uint8_t *payload, uint8_t len,
                        uint8_t &major, uint8_t &minor, uint8_t &patch)
{
    if (len < 3)
    {
        return false;
    }
    major = payload[0];
    minor = payload[1];
    patch = payload[2];
    return true;
}

// The text's length, if it fits the slot. A longer text is refused whole
// rather than truncated: nothing goes out short.
static bool textFits(const char *text, uint8_t max, uint8_t &n)
{
    n = 0;
    while (text[n] != 0)
    {
        if (++n > max)
            return false;
    }
    return true;
}

uint8_t mspEncodeBfCustomMessage(uint8_t slot, const char *text, uint8_t *out, uint8_t cap)
{
    uint8_t n;
    if (slot >= kBfCustomMsgSlots || !textFits(text, kBfCustomMsgChars, n))
    {
        return 0;
    }
    if (n == 0)
    {
        text = " ";
        n = 1;
    }
    if (cap < (uint8_t)(2 + n))
    {
        return 0;
    }
    out[0] = (uint8_t)(kBfCustomMsgSubtypeBase + slot);
    out[1] = n;
    for (uint8_t i = 0; i < n; i++)
        out[2 + i] = (uint8_t)text[i];
    return (uint8_t)(2 + n);
}

uint8_t mspEncodeInavCustomElement(uint8_t index, const char *text, uint8_t *out, uint8_t cap)
{
    uint8_t n;
    if (index >= kInavCustomElements || cap < kInavCustomElementPayload ||
        !textFits(text, kInavCustomElementChars, n))
    {
        return 0;
    }

    uint8_t k = 0;
    out[k++] = index;
    out[k++] = kInavElementTypeText; // part0: the text
    out[k++] = 0;
    out[k++] = 0;
    for (uint8_t part = 1; part < 3; part++)
    {
        out[k++] = kInavElementTypeNone;
        out[k++] = 0;
        out[k++] = 0;
    }
    out[k++] = kInavVisibilityAlways;
    out[k++] = 0;
    out[k++] = 0;
    for (uint8_t i = 0; i < kInavCustomElementChars; i++)
    {
        out[k++] = i < n ? (uint8_t)text[i] : (uint8_t)' ';
    }
    return k;
}
