#pragma once

#include <stdint.h>

#include "ControlSample.h"

class ChannelIdentify
{
public:
    static const uint16_t kMovedUs = 100;
    static const uint8_t kBaselineSamples = 5;
    static const uint8_t kMovedSamples = 2;
    static const uint32_t kAcquisitionMs = 15000;
    static const uint32_t kLeaseMs = 3000;

    static const uint8_t kMaxAux = ControlSample::kMaxAux;

    enum class State : uint8_t
    {
        Idle,
        Baselining,
        Acquiring,
        Identified,
        Rejected,
    };

    enum class Rejection : uint8_t
    {
        None,
        Ambiguous,
        NoMovement,
    };

    explicit ChannelIdentify(uint32_t leaseMs = kLeaseMs);

    void start(uint32_t now);
    void refreshLease(uint32_t now);
    void abandon();

    void update(const ControlSample &s, uint32_t now);

    void tick(uint32_t now);

    State state() const { return state_; }
    Rejection rejection() const { return rejection_; }

    uint8_t aux() const { return aux_; }
    uint16_t baselineFor(uint8_t aux) const;

    uint32_t movedMask() const;

    bool active() const { return state_ != State::Idle; }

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

    uint16_t window_[kMaxAux][kBaselineSamples];
    uint8_t next_;
    uint8_t filled_;

    uint8_t movedRun_[kMaxAux];
    bool moved_[kMaxAux];

    uint32_t epoch_;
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
