#pragma once

#include <stdint.h>

#include "ControlSample.h"

class StickGesture
{
public:
    static const uint16_t kLowBelowUs = 1250;
    static const uint16_t kHighAboveUs = 1750;

    static const uint8_t kRoll = 0;
    static const uint8_t kPitch = 1;
    static const uint8_t kYaw = 2;
    static const uint8_t kThrottle = 3;

    static const uint32_t kDwellMinMs = 300;
    static const uint32_t kDwellMaxMs = 900;
    static const uint8_t kPumps = 3;

    static const uint32_t kTotalMs = 6000;

    void sample(const ControlSample &s, uint32_t now);

    void tick(uint32_t now);

    void abandon();

    uint8_t progress() const { return pumps_; }

    bool inProgress() const { return step_ == Step::Low || step_ == Step::Centred; }

    bool takeRecognised();

private:
    enum class Step : uint8_t
    {
        Idle,
        Ready,
        Low,
        Centred,
    };

    void reset();

    Step step_ = Step::Idle;
    uint8_t pumps_ = 0;
    uint32_t since_ = 0;
    uint32_t epoch_ = 0;
    bool recognised_ = false;
};
