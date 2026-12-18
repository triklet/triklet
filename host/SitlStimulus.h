#pragma once

#include <stdint.h>

class SitlStimulus
{
public:
    static const uint32_t kInavRcIntervalMs = 100;

    enum Channel : uint8_t
    {
        kRoll = 0,
        kPitch = 1,
        kThrottle = 2,
        kYaw = 3,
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

    bool openBetaflightUdp(const char *host, uint16_t rcPort);

    bool openInavMsp(const char *host, uint16_t mspPort);

    void close();
    bool isOpen() const;

    void neutral();

    void set(Channel ch, uint16_t us);

    void armSwitch(bool up) { set(kAux1, up ? kSwitchHigh : kSwitchLow); }

    void hold(bool on) { held_ = on; }
    bool held() const { return held_; }

    bool pump(uint32_t now);

    uint32_t framesSent() const { return sent_; }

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
