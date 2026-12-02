#pragma once

#include <stdint.h>

// MSP v2-native framing, ported from ExpressLRS msp.cpp. Requests go out $X<;
// only $X> and $X! are replies. Betaflight and INAV frame identically.

// Betaflight's MSP_PORT_INBUF_SIZE. A reply that declares more is refused at
// its size field: a corrupt size would otherwise hold the decoder inside a
// frame that never ends.
static const uint8_t kMspMaxPayload = 192;

// $X< + flags + cmd(2) + size(2) + crc, before any payload.
static const uint8_t kMspRequestLen = 9;

// INAV's whole-element rewrite, the longest payload sent.
static const uint8_t kMspMaxWritePayload = 28;

uint8_t mspCrc8DvbS2(uint8_t crc, uint8_t b);
uint8_t mspCrc8DvbS2Update(uint8_t crc, const uint8_t *data, uint16_t len);

// Returns bytes written, or 0 if it would not fit or the payload exceeds
// kMspMaxWritePayload. The CRC covers flags, command, size and payload.
uint8_t mspEncodeFrame(uint16_t cmd, const uint8_t *payload, uint8_t len,
                       uint8_t *out, uint8_t cap);

class MspDecoder
{
public:
    MspDecoder() { reset(); }

    void reset();

    // Drops a part-read frame and waits for the next '$'; the count stays.
    void abandon();

    // True when a complete, checksum-valid frame is ready.
    bool feed(uint8_t b);

    uint16_t cmd() const { return cmd_; }
    const uint8_t *payload() const { return buf_; }
    uint8_t length() const { return offset_; }

    // The FC answered '!' (upstream drops these; here refusal must differ from
    // silence).
    bool errorReply() const { return error_; }

    // Bytes outside any frame, v1 frames included: the symptom of a wrong baud.
    uint32_t discarded() const { return discarded_; }

    // No frame open, so a non-'$' byte belongs to the out-of-frame sink.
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
