#pragma once

#include <stdint.h>

#include "BleScanPolicy.h"
#include "CameraBond.h"
#include "CameraDrivers.h"
#include "Discovery.h"

// The loop task's half of the radio: derives the scan policy, keeps the
// detected set's filter and availability, and feeds discovery. The central runs
// the scan asked for and hands back adverts.

struct BleScan
{
    BlePolicy policy;
    bool runs;
    bool setup; // the Setup transmit level; apart from policy since the status scan runs in both modes
    BondList watched;

    BleScan()
        : policy(BlePolicy::Run), runs(false), setup(false), watched()
    {
    }

    bool operator==(const BleScan &o) const
    {
        return policy == o.policy && runs == o.runs && setup == o.setup && watched == o.watched;
    }
};

// An advertisement and, under an active scan, its scan response.
static const uint8_t kAdvertBytes = 62;
struct BleAdvert
{
    BleBond bond;
    uint32_t ms;
    int8_t rssi;
    uint8_t len;
    uint8_t payload[kAdvertBytes];
};

struct CameraScanFacts
{
    bool gated;                // This boot loaded the camera function off
    bool lazy;                 // This boot loaded the lazy start on
    uint8_t count;             // cameras in the set
    bool windowOpen;           // The detection window, true until it has opened
    bool wantsActiveReadiness; // ActiveCamera's RUN_LISTEN

    CameraScanFacts()
        : gated(false), lazy(false), count(0), windowOpen(true), wantsActiveReadiness(false)
    {
    }
};

class CameraScan
{
public:
    explicit CameraScan(const CameraDrivers &drivers);

    // Derived, never set: RUN until enterSetup(); in Setup, UPDATE over PAIRING
    // over DISCOVERY over NORMAL.
    BlePolicy policy() const;
    // One way; true on the call that enters.
    bool enterSetup()
    {
        const bool entered = !setup_;
        setup_ = true;
        return entered;
    }
    // A bind has the radio: scanning and availability are suspended.
    void beginPairing() { pairing_ = true; }
    void endPairing() { pairing_ = false; }
    // The facts below are overwritten by setPass() every pass; a suite may set
    // one directly. Window closed, empty set, or camera function off. True
    // until the first pass.
    void setNothingToHear(bool nothing) { nothingToHear_ = nothing; }
    void setListeningForReadiness(bool want) { wantListen_ = want; }
    // Lazy start on and the window closed over a non-empty set; yields to
    // discovery, a bind and RUN_LISTEN.
    void setStatusScan(bool want) { statusScan_ = want; }
    // Outranks every other policy; an open discovery is closed, not paused.
    void setUpdating(bool updating)
    {
        if (updating && !updating_)
        {
            closeDiscovery();
        }
        updating_ = updating;
    }
    bool updating() const { return updating_; }
    void setPass(const CameraScanFacts &f);
    BleScan want() const;

    // In the order heard; availability and discovery both consume it.
    void hear(const BleAdvert &a);
    // After the pass's advertisements; ends SETUP_DISCOVERY at the dwell.
    void update(uint32_t now)
    {
        lastPass_ = now;
        discovery_.update(now);
    }
    bool statusScanning() const { return statusScan_; }
    uint32_t lastPass() const { return lastPass_; }

    // Refused in RUN and during a bind, and wherever Discovery::start refuses.
    bool startDiscovery(const CameraRecord *records, uint8_t count, uint32_t now);
    bool selectCandidate(const BleBond &bond, DiscoveryCandidate &out) { return discovery_.select(bond, out); }
    void closeDiscovery() { discovery_.close(); }
    const Discovery &discovery() const { return discovery_; }

    // Longer than any window if never seen.
    uint32_t msSinceAdvertised(const CameraRecord &record, uint32_t now) const;
    // A connected peripheral stops advertising, so a held camera is detected by
    // its link.
    bool connected(const CameraRecord &record) const;
    // Pushed by CameraSet after every membership change. Filtered by address,
    // not model: a paired camera's advertisement may carry nothing to classify,
    // and unpaired cameras of a known model would fill a table sized for the
    // set.
    void watch(const CameraRecord *records, uint8_t count) { seen_.watch(records, count); }
    CameraReadiness readiness(const CameraRecord &record) const;
    SeenTable::Reading seenReading(const CameraRecord &record, uint32_t now) const;

private:
    const CameraDrivers &drivers_;
    bool setup_;
    bool pairing_;
    bool nothingToHear_;
    bool wantListen_;
    bool statusScan_;
    bool updating_;
    uint32_t lastPass_;
    SeenTable seen_;
    Discovery discovery_;
};
