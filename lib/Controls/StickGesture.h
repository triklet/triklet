#pragma once

#include <stdint.h>

#include "ControlSample.h"

// The transmitter Setup-entry gesture: three pitch-low pumps with throttle low
// and roll and yaw centred. A pump is pitch low, then centred, each for a
// dwell in bounds. Anything else restarts it, and it begins only once pitch is
// seen centred, so a stick held since power-up starts nothing. Armed state is
// not an input.
class StickGesture
{
public:
    // The FC CMS stick thresholds, fixed; the FC's are not read.
    static const uint16_t kLowBelowUs = 1250;
    static const uint16_t kHighAboveUs = 1750;

    // Where a sample carries each stick: MSP_RC's internal axis order on both
    // platforms.
    static const uint8_t kRoll = 0;
    static const uint8_t kPitch = 1;
    static const uint8_t kYaw = 2;
    static const uint8_t kThrottle = 3;

    static const uint32_t kDwellMinMs = 300;
    static const uint32_t kDwellMaxMs = 900;
    static const uint8_t kPumps = 3;

    // From pitch first leaving centre; six maximal dwells fit inside it.
    static const uint32_t kTotalMs = 6000;

    void sample(const ControlSample &s, uint32_t now);

    // A pass with no sample: a dwell past its ceiling still ends the gesture.
    void tick(uint32_t now);

    // Setup entry stopped taking requests.
    void abandon();

    // Pumps completed, each on its return to centre (the OSD's SETUP n/3).
    uint8_t progress() const { return pumps_; }

    // Pitch has left centre since recognition began.
    bool inProgress() const { return step_ == Step::Low || step_ == Step::Centred; }

    // True once per recognised gesture.
    bool takeRecognised();

private:
    enum class Step : uint8_t
    {
        Idle,  // waiting to see pitch centred at rest
        Ready, // at rest, waiting for the first pull
        Low,
        Centred,
    };

    void reset();

    Step step_ = Step::Idle;
    uint8_t pumps_ = 0;
    uint32_t since_ = 0; // the current dwell's first sample
    uint32_t epoch_ = 0;
    bool recognised_ = false;
};
