#pragma once

#include <stdint.h>

static const uint8_t kMspMaxPayload = 192;

static const uint8_t kMspRequestLen = 9;

static const uint8_t kMspMaxWritePayload = 28;

uint8_t mspCrc8DvbS2(uint8_t crc, uint8_t b);
uint8_t mspCrc8DvbS2Update(uint8_t crc, const uint8_t *data, uint16_t len);

uint8_t mspEncodeFrame(uint16_t cmd, const uint8_t *payload, uint8_t len,
                       uint8_t *out, uint8_t cap);

class MspDecoder
{
public:
    MspDecoder() { reset(); }

    void reset();

    void abandon();

    bool feed(uint8_t b);

    uint16_t cmd() const { return cmd_; }
    const uint8_t *payload() const { return buf_; }
    uint8_t length() const { return offset_; }

    bool errorReply() const { return error_; }

    uint32_t discarded() const { return discarded_; }

    bool idle() const { return state_ == S::Dollar; }

private:
    enum class S : uint8_t
    {
        Dollar,
        Version,
        Dir,
        Flags,
        CmdLo,
        CmdHi,
        SizeLo,
        SizeHi,
        Payload,
        Crc,
    };

    void startFrame(bool isError);

    S state_;
    uint8_t buf_[kMspMaxPayload];
    uint16_t cmd_;
    uint16_t remaining_;
    uint8_t offset_;
    uint8_t crc_;
    bool error_;
    uint32_t discarded_;
};
