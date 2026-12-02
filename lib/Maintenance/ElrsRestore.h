#pragma once

#include <stdint.h>

#include "MspClient.h"

// Trigger of the ExpressLRS serial update receiver, a second protocol on the
// FC UART beside MSP. The first byte tells them apart: '$' MSP, 0xA5 the
// maintenance magic, 0xEC this. Only bytes no MSP frame claimed reach it.
//
//     EC <frame_size> 32 'b' 'l' [key...] <crc8 poly 0xD5, from the type byte>
//
// The key is not checked: upstream's flasher sends the ESP8266 default "ESP82"
// to an ESP32 too. There is no negative acknowledgement; the host resends.

// The ExpressLRS receiver's default UART rate; the trigger is recognised at it
// as well as at the MSP rate.
static const uint32_t kElrsRxBaud = 420000;

// The FC UART rests at the MSP rate, is held at a rate the wire was read at,
// or belongs to the host once a trigger is taken.
class ElrsRestore : public MspOutOfFrameSink
{
public:
    // No MSP from the FC for this long admits a trigger; matches the Setup
    // request's FC identification window.
    static const uint32_t kSilenceMs = 2000;

    // How long a rate read off the wire is held. Must outlast the gap before
    // the host resends (upstream sends its trigger 200 ms after ROM training).
    static const uint32_t kRateHoldMs = 400;

    // mspBaud is the link's own rate, 115200 by default.
    explicit ElrsRestore(uint32_t mspBaud)
        : mspBaud_(mspBaud) { reset(); }

    void reset();

    // Once a pass, before the port is drained. inSetup refuses the trigger
    // (it would write the slot Setup's update route uses); fcFrames is
    // MspClient::fcFrames(); wireBaud is fcSerialTakeWireBaud(), 0 when no
    // burst just closed.
    void pass(uint32_t now, bool inSetup, uint32_t fcFrames, uint32_t wireBaud);

    // True also before the FC has ever spoken: an unconfigured installation is
    // when a restore is most needed.
    bool silent() const
    {
        return !haveFcFrame_ || (uint32_t)(now_ - lastFcFrameMs_) >= kSilenceMs;
    }

    // The rate the FC UART should be open at this pass.
    uint32_t listenRate() const;

    void feed(uint8_t b) override;

    // True once per accepted trigger. The port is the host's from then on:
    // stop draining and send nothing more.
    bool takeTrigger();

    // Why the last opened frame was discarded.
    enum class Reject : uint8_t
    {
        None,
        Length, // frame_size below 4 or past what CRSF allows
        Crc,
        Type,      // not CRSF_FRAMETYPE_COMMAND
        Command,   // a command frame, but not 'b','l'
        NotSilent, // valid, and the FC is serving MSP
        InSetup,   // valid, and the bridge is in SETUP
    };

    uint32_t accepted() const { return accepted_; }
    uint32_t rejected() const { return rejected_; }
    Reject lastReject() const { return lastReject_; }

    // Bytes that opened no frame; at the wrong rate this is all there is.
    uint32_t noise() const { return noise_; }

private:
    static const uint8_t kMaxFrameSize = 62;  // CRSF maximum
    static const uint8_t kSync = 0xEC;        // CRSF_ADDRESS_CRSF_RECEIVER
    static const uint8_t kTypeCommand = 0x32; // CRSF_FRAMETYPE_COMMAND

    enum class S : uint8_t
    {
        Sync,
        Size,
        Body,
    };

    // The UART reports the wire's shortest low pulse regardless of its own
    // rate. A reading within a quarter of either rate holds that rate for
    // kRateHoldMs; the bands exclude a two-bit low at 420000 (210000).
    void noteWireBaud(uint32_t pulseBaud);
    void holdRate(uint32_t rate);

    void reject(Reject why);
    void dispatch();

    uint32_t mspBaud_;

    S state_;
    uint8_t size_; // frame_size: type + payload + crc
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
