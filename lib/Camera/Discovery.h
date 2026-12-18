#pragma once

#include <stdint.h>

#include "CameraAdvert.h"
#include "CameraBond.h"

class CameraDrivers;

struct DiscoveryCandidate
{
    BleBond bond;
    AdvertIdentity identity;
    char name[kCameraNameChars + 1];
    bool awakeKnown;
    bool awake;
    int8_t rssi;

    DiscoveryCandidate()
        : bond(), identity(), name(), awakeKnown(false), awake(false), rssi(0) {}
};

void readAdvertPayload(const uint8_t *payload, uint16_t len, AdvertFacts &f, uint16_t *services,
                       uint8_t cap);
static const uint8_t kAdvertServices = 8;

bool classifyAdvert(const CameraDrivers &drivers, const AdvertFacts &f, DiscoveryCandidate &out);

enum class DiscoveryState : uint8_t
{
    Idle = 0,
    Scanning = 1,
    Complete = 2,
};

inline const char *discoveryStateName(DiscoveryState s)
{
    switch (s)
    {
    case DiscoveryState::Idle:
        return "Idle";
    case DiscoveryState::Scanning:
        return "Scanning";
    case DiscoveryState::Complete:
        return "Complete";
    }
    return "?";
}

class Discovery
{
public:
    static const uint8_t kCandidates = 8;
    static const uint32_t kBoundMs = 30000;
    static const uint32_t kDwellMs = kBoundMs;

    Discovery();

    bool start(const CameraRecord *records, uint8_t count, uint32_t now);

    void offer(const CameraDrivers &drivers, const AdvertFacts &f);
    void offer(const DiscoveryCandidate &c);

    void update(uint32_t now);

    bool select(const BleBond &bond, DiscoveryCandidate &out);

    void close();

    DiscoveryState state() const { return state_; }
    bool scanning() const { return state_ == DiscoveryState::Scanning; }
    uint8_t count() const { return count_; }
    bool truncated() const { return truncated_; }
    bool noCameras() const { return state_ == DiscoveryState::Complete && count_ == 0; }
    const DiscoveryCandidate *at(uint8_t i) const { return i < count_ ? &list_[i] : nullptr; }
    uint32_t elapsedMs(uint32_t now) const;

private:
    void reset();

    DiscoveryState state_;
    uint32_t startMs_;
    SeenTable paired_;
    DiscoveryCandidate list_[kCandidates];
    uint8_t count_;
    bool truncated_;
};
