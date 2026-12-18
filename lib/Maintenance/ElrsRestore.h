#pragma once

#include <stdint.h>

#include "MspClient.h"

static const uint32_t kElrsRxBaud = 420000;

class ElrsRestore : public MspOutOfFrameSink
{
public:
    static const uint32_t kSilenceMs = 2000;

    static const uint32_t kRateHoldMs = 400;

    explicit ElrsRestore(uint32_t mspBaud)
        : mspBaud_(mspBaud) { reset(); }

    void reset();

    void pass(uint32_t now, bool inSetup, uint32_t fcFrames, uint32_t wireBaud);

    bool silent() const
    {
        return !haveFcFrame_ || (uint32_t)(now_ - lastFcFrameMs_) >= kSilenceMs;
    }

    uint32_t listenRate() const;

    void feed(uint8_t b) override;

    bool takeTrigger();

    enum class Reject : uint8_t
    {
        None,
        Length,
        Crc,
        Type,
        Command,
        NotSilent,
        InSetup,
    };

    uint32_t accepted() const { return accepted_; }
    uint32_t rejected() const { return rejected_; }
    Reject lastReject() const { return lastReject_; }

    uint32_t noise() const { return noise_; }

private:
    static const uint8_t kMaxFrameSize = 62;
    static const uint8_t kSync = 0xEC;
    static const uint8_t kTypeCommand = 0x32;

    enum class S : uint8_t
    {
        Sync,
        Size,
        Body,
    };

    void noteWireBaud(uint32_t pulseBaud);
    void holdRate(uint32_t rate);

    void reject(Reject why);
    void dispatch();

    uint32_t mspBaud_;

    S state_;
    uint8_t size_;
    uint8_t offset_;
    uint8_t body_[kMaxFrameSize];

    uint32_t now_;
    bool inSetup_;
    uint32_t fcFrames_;
    uint32_t lastFcFrameMs_;
    bool haveFcFrame_;

    uint32_t rateHeldUntilMs_;
    uint32_t heldRate_;

    bool triggered_;
    uint32_t accepted_;
    uint32_t rejected_;
    uint32_t noise_;
    Reject lastReject_;
};
