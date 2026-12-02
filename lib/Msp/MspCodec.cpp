#include "MspCodec.h"

uint8_t mspCrc8DvbS2(uint8_t crc, uint8_t b)
{
    // bf/src/main/common/crc.h:33 -- crc8_calc with polynomial 0xD5.
    crc ^= b;
    for (int i = 0; i < 8; i++)
    {
        crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0xD5) : (uint8_t)(crc << 1);
    }
    return crc;
}

uint8_t mspCrc8DvbS2Update(uint8_t crc, const uint8_t *data, uint16_t len)
{
    for (uint16_t i = 0; i < len; i++)
        crc = mspCrc8DvbS2(crc, data[i]);
    return crc;
}

uint8_t mspEncodeFrame(uint16_t cmd, const uint8_t *payload, uint8_t len,
                       uint8_t *out, uint8_t cap)
{
    if (len > kMspMaxWritePayload || cap < kMspRequestLen + len)
    {
        return 0;
    }

    uint8_t n = 0;
    out[n++] = '$';
    out[n++] = 'X';
    out[n++] = '<';

    // The checksum covers everything after the direction byte.
    const uint8_t body = n;
    out[n++] = 0; // flags
    out[n++] = (uint8_t)(cmd & 0xFF);
    out[n++] = (uint8_t)(cmd >> 8);
    out[n++] = len; // size, 16 bit
    out[n++] = 0;
    for (uint8_t i = 0; i < len; i++)
        out[n++] = payload[i];
    out[n] = mspCrc8DvbS2Update(0, out + body, (uint16_t)(n - body));
    return (uint8_t)(n + 1);
}

void MspDecoder::reset()
{
    abandon();
    discarded_ = 0;
}

void MspDecoder::abandon()
{
    startFrame(false);
    state_ = S::Dollar;
}

void MspDecoder::startFrame(bool isError)
{
    cmd_ = 0;
    remaining_ = 0;
    offset_ = 0;
    crc_ = 0;
    error_ = isError;
}

// The state sequence is upstream's (elrs msp.cpp, processReceivedByte), with
// two departures it names: a '!' frame is a reply here, and a size longer
// than the buffer is refused rather than written past it.
bool MspDecoder::feed(uint8_t b)
{
    switch (state_)
    {
    case S::Dollar:
        if (b == '$')
            state_ = S::Version;
        else
            discarded_++;
        return false;

    case S::Version:
        if (b == 'X')
        {
            state_ = S::Dir;
            return false;
        }
        // Not v2-native: the '$' was something else's.
        discarded_ += 2;
        state_ = (b == '$') ? S::Version : S::Dollar;
        return false;

    case S::Dir:
        // Nothing addresses this bridge, so a request means a shared port.
        if (b != '>' && b != '!')
        {
            discarded_ += 3;
            state_ = (b == '$') ? S::Version : S::Dollar;
            return false;
        }
        startFrame(b == '!');
        state_ = S::Flags;
        return false;

    case S::Flags:
        crc_ = mspCrc8DvbS2(crc_, b);
        state_ = S::CmdLo;
        return false;

    case S::CmdLo:
        crc_ = mspCrc8DvbS2(crc_, b);
        cmd_ = b;
        state_ = S::CmdHi;
        return false;

    case S::CmdHi:
        crc_ = mspCrc8DvbS2(crc_, b);
        cmd_ = (uint16_t)(cmd_ | ((uint16_t)b << 8));
        state_ = S::SizeLo;
        return false;

    case S::SizeLo:
        crc_ = mspCrc8DvbS2(crc_, b);
        remaining_ = b;
        state_ = S::SizeHi;
        return false;

    case S::SizeHi:
        crc_ = mspCrc8DvbS2(crc_, b);
        remaining_ = (uint16_t)(remaining_ | ((uint16_t)b << 8));
        // Nothing asked for is this long, so the header is corrupt or someone
        // else's: its eight bytes are dropped and the rest is scanned.
        if (remaining_ > kMspMaxPayload)
        {
            discarded_ += 8;
            state_ = S::Dollar;
            return false;
        }
        state_ = remaining_ ? S::Payload : S::Crc;
        return false;

    case S::Payload:
        crc_ = mspCrc8DvbS2(crc_, b);
        buf_[offset_++] = b;
        if (--remaining_ == 0)
            state_ = S::Crc;
        return false;

    case S::Crc:
        if (crc_ != b)
        {
            discarded_++;
            state_ = S::Dollar;
            return false;
        }
        state_ = S::Dollar;
        return true;
    }

    state_ = S::Dollar;
    return false;
}
