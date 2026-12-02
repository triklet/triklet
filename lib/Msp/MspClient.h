#pragma once

#include <stdint.h>

#include "MspCodec.h"
#include "MspPort.h"
#include "MspRetry.h"

// One transaction at a time, a deadline on each, a flat post-terminal backoff.
// Never blocks.

// Receives only bytes no MSP frame claims, for protocols sharing the UART.
class MspOutOfFrameSink
{
public:
    virtual ~MspOutOfFrameSink() {}
    virtual void feed(uint8_t b) = 0;
};

// Both sinks see every byte; they open on different first bytes (0xA5, 0xEC).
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
        None, // nothing has terminated since the last take()
        Answered,
        Rejected, // the FC replied '!': understood and refused
        TimedOut,
        Unsendable, // the port would not take the frame; never went out
    };

    // No default: the deadline is the caller's measured choice.
    explicit MspClient(uint32_t deadlineMs)
        : deadlineMs_(deadlineMs), retry_(), decoder_(),
          pending_(0), startedAt_(0), outcome_(Outcome::None),
          replyCmd_(0), replyLen_(0), unmatched_(0), fcFrames_(0), timeouts_(0),
          rx_(), rxLen_(0), rxNext_(0), sink_(nullptr), held_(false) {}

    void setOutOfFrameSink(MspOutOfFrameSink *sink) { sink_ = sink; }

    // Refuses request() while the port is at a rate the FC does not speak;
    // update() and the deadline carry on.
    void holdRequests(bool held) { held_ = held; }

    // False while one is outstanding, the backoff has not elapsed, or
    // requests are held.
    bool request(uint16_t cmd, uint32_t now) { return request(cmd, nullptr, 0, now); }

    // For the OSD writes; the FC acks with an empty reply or refuses with '!'.
    bool request(uint16_t cmd, const uint8_t *payload, uint8_t len, uint32_t now);

    // Drains what has arrived and applies the deadline. Bounded per call.
    void update(uint32_t now);

    bool outstanding() const { return retry_.outstanding(); }
    bool mayRequest(uint32_t now) const { return !held_ && retry_.mayStart(now); }
    uint32_t msUntilMayRequest(uint32_t now) const { return retry_.msUntilMayStart(now); }

    // payload is valid until the next update().
    struct Reply
    {
        Outcome outcome;
        uint16_t cmd; // what terminated; a timeout names its command too
        const uint8_t *payload;
        uint8_t len;
    };

    // Outcome None until the next terminal result.
    Reply take();

    const MspDecoder &decoder() const { return decoder_; }

    // Cleared by a matching reply, answer or refusal; not by bad or unmatched
    // frames. An unsendable request neither advances nor clears it.
    uint8_t consecutiveTimeouts() const { return timeouts_; }

    // Includes late answers to timed-out requests.
    uint32_t unmatched() const { return unmatched_; }

    // Valid frames from the FC, matched or not. Stops advancing in passthrough,
    // which the serial update receiver waits for.
    uint32_t fcFrames() const { return fcFrames_; }

private:
    // Per pass, so a flooded port cannot hold the loop.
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

    // Held across passes: update() stops at a whole frame.
    uint8_t rx_[kBytesPerUpdate];
    uint8_t rxLen_;
    uint8_t rxNext_;

    MspOutOfFrameSink *sink_;
    bool held_;
};
