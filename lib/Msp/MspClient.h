#pragma once

#include <stdint.h>

#include "MspCodec.h"
#include "MspPort.h"
#include "MspRetry.h"

class MspOutOfFrameSink
{
public:
    virtual ~MspOutOfFrameSink() {}
    virtual void feed(uint8_t b) = 0;
};

class MspOutOfFrameSinkPair : public MspOutOfFrameSink
{
public:
    MspOutOfFrameSinkPair(MspOutOfFrameSink &first, MspOutOfFrameSink &second)
        : first_(first), second_(second) {}

    void feed(uint8_t b) override
    {
        first_.feed(b);
        second_.feed(b);
    }

private:
    MspOutOfFrameSink &first_;
    MspOutOfFrameSink &second_;
};

class MspClient
{
public:
    enum class Outcome : uint8_t
    {
        None,
        Answered,
        Rejected,
        TimedOut,
        Unsendable,
    };

    explicit MspClient(uint32_t deadlineMs)
        : deadlineMs_(deadlineMs), retry_(), decoder_(),
          pending_(0), startedAt_(0), outcome_(Outcome::None),
          replyCmd_(0), replyLen_(0), unmatched_(0), fcFrames_(0), timeouts_(0),
          rx_(), rxLen_(0), rxNext_(0), sink_(nullptr), held_(false) {}

    void setOutOfFrameSink(MspOutOfFrameSink *sink) { sink_ = sink; }

    void holdRequests(bool held) { held_ = held; }

    bool request(uint16_t cmd, uint32_t now) { return request(cmd, nullptr, 0, now); }

    bool request(uint16_t cmd, const uint8_t *payload, uint8_t len, uint32_t now);

    void update(uint32_t now);

    bool outstanding() const { return retry_.outstanding(); }
    bool mayRequest(uint32_t now) const { return !held_ && retry_.mayStart(now); }
    uint32_t msUntilMayRequest(uint32_t now) const { return retry_.msUntilMayStart(now); }

    struct Reply
    {
        Outcome outcome;
        uint16_t cmd;
        const uint8_t *payload;
        uint8_t len;
    };

    Reply take();

    const MspDecoder &decoder() const { return decoder_; }

    uint8_t consecutiveTimeouts() const { return timeouts_; }

    uint32_t unmatched() const { return unmatched_; }

    uint32_t fcFrames() const { return fcFrames_; }

private:
    static const uint8_t kBytesPerUpdate = 64;

    uint32_t deadlineMs_;
    PostTerminalRetry retry_;
    MspDecoder decoder_;

    uint16_t pending_;
    uint32_t startedAt_;
    Outcome outcome_;

    uint16_t replyCmd_;
    uint8_t replyLen_;
    uint32_t unmatched_;
    uint32_t fcFrames_;
    uint8_t timeouts_;

    uint8_t rx_[kBytesPerUpdate];
    uint8_t rxLen_;
    uint8_t rxNext_;

    MspOutOfFrameSink *sink_;
    bool held_;
};
