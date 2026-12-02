#pragma once

#include <stdint.h>

#include "CameraAdvert.h"
#include "CameraBond.h"

class CameraDrivers;

// The Pair sheet's discovery scan, pure, on the loop task:
//
//   Idle --start()--> Scanning --dwell elapsed--> Complete
//   Scanning | Complete --select()--> Idle   (the candidate goes to Pairing)
//   Scanning | Complete --close()---> Idle   (the list is discarded)

// One candidate row, 33 bytes. A row with no model is shown by its maker's name
// and never paired.
struct DiscoveryCandidate
{
    BleBond bond;
    AdvertIdentity identity;
    char name[kCameraNameChars + 1]; // the advertised name, truncated; "" until heard
    bool awakeKnown;                 // the family carries an awake bit and it was heard
    bool awake;
    int8_t rssi; // the latest; shown, never used to choose

    DiscoveryCandidate()
        : bond(), identity(), name(), awakeKnown(false), awake(false), rssi(0) {}
};

// Reads the first manufacturer data, the first local name and up to `cap`
// 16-bit service uuids. Pointers refer into `payload`, which must outlive `f`.
// A malformed structure ends the walk and keeps what was read.
void readAdvertPayload(const uint8_t *payload, uint16_t len, AdvertFacts &f, uint16_t *services,
                       uint8_t cap);
static const uint8_t kAdvertServices = 8; // more than any camera lists (the Nano, three)

// Discovery only; a paired camera is matched by address and never
// re-identified. The Nano's rule needs its scan response, which is why
// discovery scans actively.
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
    static const uint8_t kCandidates = 8; // 288 bytes
    // The dwell is the bound itself, the only value that cannot conclude too
    // early.
    static const uint32_t kBoundMs = 30000;
    static const uint32_t kDwellMs = kBoundMs;

    Discovery();

    // Paired addresses are never offered; a full set refuses. A start while
    // scanning restarts with an empty list.
    bool start(const CameraRecord *records, uint8_t count, uint32_t now);

    // Ignored unless Scanning; past the bound the list is kept and truncated()
    // set. The registry is an argument because a Discovery is copied by value
    // for the Setup page.
    void offer(const CameraDrivers &drivers, const AdvertFacts &f);
    void offer(const DiscoveryCandidate &c);

    void update(uint32_t now); // completes when the dwell elapses, never on the first hit

    // Only for an address in this scan's list; ends the scan. The bridge never
    // chooses.
    bool select(const BleBond &bond, DiscoveryCandidate &out);

    void close();

    DiscoveryState state() const { return state_; }
    bool scanning() const { return state_ == DiscoveryState::Scanning; }
    uint8_t count() const { return count_; }
    bool truncated() const { return truncated_; }
    bool noCameras() const { return state_ == DiscoveryState::Complete && count_ == 0; }
    const DiscoveryCandidate *at(uint8_t i) const { return i < count_ ? &list_[i] : nullptr; }
    uint32_t elapsedMs(uint32_t now) const; // capped at the dwell

private:
    void reset();

    DiscoveryState state_;
    uint32_t startMs_;
    SeenTable paired_; // the set's addresses; its heard times go unread
    DiscoveryCandidate list_[kCandidates];
    uint8_t count_;
    bool truncated_;
};
