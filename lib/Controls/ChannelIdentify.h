#pragma once

#include <stdint.h>

#include "ControlSample.h"

// Identify Channel: which AUX channel the user moved. Proposes no range and
// infers no control type.

class ChannelIdentify
{
public:
    // Detection thresholds; kMovedUs is not the range hysteresis.
    static const uint16_t kMovedUs = 100;
    static const uint8_t kBaselineSamples = 5;
    static const uint8_t kMovedSamples = 2;
    static const uint32_t kAcquisitionMs = 15000;
    // The default lease; a client polling slower passes its own.
    static const uint32_t kLeaseMs = 3000;

    // Indexed by AUX, so the four stick channels are not allocated.
    static const uint8_t kMaxAux = ControlSample::kMaxAux;

    enum class State : uint8_t
    {
        Idle,
        Baselining,
        Acquiring,
        Identified, // one channel moved; still watching for a second
        Rejected,
    };

    enum class Rejection : uint8_t
    {
        None,
        Ambiguous,  // move only one control
        NoMovement, // move a control at all
    };

    // The operation is abandoned once leaseMs passes with no refreshLease().
    explicit ChannelIdentify(uint32_t leaseMs = kLeaseMs);

    void start(uint32_t now); // Explicit user action only
    void refreshLease(uint32_t now);
    void abandon(); // Cancel, disconnect, closed page

    void update(const ControlSample &s, uint32_t now);

    // Fires the deadlines when MSP_RC has stopped and update() is not called.
    void tick(uint32_t now);

    State state() const { return state_; }
    Rejection rejection() const { return rejection_; }

    // The identified AUX number (1 = channel 5); 0 when none.
    uint8_t aux() const { return aux_; }
    uint16_t baselineFor(uint8_t aux) const;

    // Bit n-1 for AUX n; kept through an Ambiguous rejection so the page can
    // name them.
    uint32_t movedMask() const;

    // MSP_RC is polled while true, whatever controls are configured.
    bool active() const { return state_ != State::Idle; }

    // Measured from start(): an interruption does not restart the clock.
    uint32_t elapsedMs(uint32_t now) const { return state_ == State::Idle ? 0 : now - startedAt_; }

private:
    void reset();
    void finishBaseline();
    void rejectWith(Rejection r);
    void characterise(const ControlSample &s);

    State state_;
    Rejection rejection_;
    uint8_t aux_;

    uint32_t leaseMs_;
    uint32_t startedAt_;
    uint32_t leaseAt_;

    uint8_t auxCount_;
    uint16_t baseline_[kMaxAux];

    // Consecutive qualified samples for the baseline median.
    uint16_t window_[kMaxAux][kBaselineSamples];
    uint8_t next_;   // write index
    uint8_t filled_; // consecutive qualified samples in the window

    uint8_t movedRun_[kMaxAux];
    bool moved_[kMaxAux];

    uint32_t epoch_; // No predicate spans two of these
    bool haveEpoch_;
};

inline const char *channelIdentifyStateName(ChannelIdentify::State s)
{
    switch (s)
    {
    case ChannelIdentify::State::Idle:
        return "Idle";
    case ChannelIdentify::State::Baselining:
        return "Baselining";
    case ChannelIdentify::State::Acquiring:
        return "Acquiring";
    case ChannelIdentify::State::Identified:
        return "Identified";
    case ChannelIdentify::State::Rejected:
        return "Rejected";
    }
    return "?";
}

inline const char *channelIdentifyRejectionName(ChannelIdentify::Rejection r)
{
    switch (r)
    {
    case ChannelIdentify::Rejection::None:
        return "None";
    case ChannelIdentify::Rejection::Ambiguous:
        return "Ambiguous";
    case ChannelIdentify::Rejection::NoMovement:
        return "NoMovement";
    }
    return "?";
}
