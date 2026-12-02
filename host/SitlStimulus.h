#pragma once

#include <stdint.h>

// Simulator stimulus, not an FC-link capability: drives a SITL flight
// controller's RC input. It frames its own bytes on its own socket so the
// bridge's MspClient has no path to it; it must not include FcLink.h or
// OsdWriter.h, and nothing here belongs in lib/Msp/msp_ids.h.
//
//     Betaflight -> UDP RC :9004                    (no MSP connection)
//     INAV       -> TCP MSP stimulus, UART2 :5761   (MSP_SET_RAW_RC at >= 5 Hz)

class SitlStimulus
{
public:
    // Slower than INAV's MSP RX floor (5 Hz) and the FC treats RC as lost.
    static const uint32_t kInavRcIntervalMs = 100; // 10 Hz, twice the floor

    // Raw transmitter order under `map AETR1234`, not the internal order
    // MSP_RC reports back (roll, pitch, yaw, throttle).
    enum Channel : uint8_t
    {
        kRoll = 0,
        kPitch = 1,
        kThrottle = 2, // raw index 2; MSP_RC reports throttle at index 3
        kYaw = 3,      // raw index 3; MSP_RC reports yaw at index 2
        kAux1 = 4,
        kAux2 = 5,
        kAux3 = 6,
        kAux4 = 7,
    };

    static const uint8_t kChannels = 8;
    static const uint16_t kCentre = 1500;
    static const uint16_t kThrottleLow = 1000;
    static const uint16_t kSwitchLow = 1000;
    static const uint16_t kSwitchHigh = 1800;

    SitlStimulus();
    ~SitlStimulus();

    // Betaflight: host and the simulator's RC port (9004), UDP. No MSP.
    bool openBetaflightUdp(const char *host, uint16_t rcPort);

    // INAV: host and the discovered stimulus UART's TCP port. MSP.
    bool openInavMsp(const char *host, uint16_t mspPort);

    void close();
    bool isOpen() const;

    // Neutral sticks, throttle low, AUX1 low: the state a run starts and ends
    // in.
    void neutral();

    void set(Channel ch, uint16_t us);

    void armSwitch(bool up) { set(kAux1, up ? kSwitchHigh : kSwitchLow); }

    // While held, pump() sends nothing and reports success: the FC sees RC
    // lost.
    void hold(bool on) { held_ = on; }
    bool held() const { return held_; }

    // Sends the channel set if due; call every pass. False if the transport
    // refused.
    bool pump(uint32_t now);

    uint32_t framesSent() const { return sent_; }

    // Time of the first successful send, 0 until then.
    uint32_t firstFrameMs() const { return firstSentMs_; }

private:
    SitlStimulus(const SitlStimulus &) = delete;
    SitlStimulus &operator=(const SitlStimulus &) = delete;

    bool sendBetaflightUdp();
    bool sendInavMsp();

    enum class Mode : uint8_t
    {
        None,
        BetaflightUdp,
        InavMsp
    };

    Mode mode_;
    bool held_;
    uint16_t ch_[kChannels];
    uint32_t nextDueMs_;
    uint32_t sent_;
    uint32_t firstSentMs_;

#if defined(_WIN32)
    uintptr_t sock_;
#else
    int sock_;
#endif
};
