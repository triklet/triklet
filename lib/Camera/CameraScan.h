#pragma once

#include <stdint.h>

#include "BleScanPolicy.h"
#include "CameraBond.h"
#include "CameraDrivers.h"
#include "Discovery.h"

struct BleScan
{
    BlePolicy policy;
    bool runs;
    bool setup;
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
    bool gated;
    bool lazy;
    uint8_t count;
    bool windowOpen;
    bool wantsActiveReadiness;

    CameraScanFacts()
        : gated(false), lazy(false), count(0), windowOpen(true), wantsActiveReadiness(false)
    {
    }
};

class CameraScan
{
public:
    explicit CameraScan(const CameraDrivers &drivers);

    BlePolicy policy() const;
    bool enterSetup()
    {
        const bool entered = !setup_;
        setup_ = true;
        return entered;
    }
    void beginPairing() { pairing_ = true; }
    void endPairing() { pairing_ = false; }
    void setNothingToHear(bool nothing) { nothingToHear_ = nothing; }
    void setListeningForReadiness(bool want) { wantListen_ = want; }
    void setStatusScan(bool want) { statusScan_ = want; }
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

    void hear(const BleAdvert &a);
    void update(uint32_t now)
    {
        lastPass_ = now;
        discovery_.update(now);
    }
    bool statusScanning() const { return statusScan_; }
    uint32_t lastPass() const { return lastPass_; }

    bool startDiscovery(const CameraRecord *records, uint8_t count, uint32_t now);
    bool selectCandidate(const BleBond &bond, DiscoveryCandidate &out) { return discovery_.select(bond, out); }
    void closeDiscovery() { discovery_.close(); }
    const Discovery &discovery() const { return discovery_; }

    uint32_t msSinceAdvertised(const CameraRecord &record, uint32_t now) const;
    bool connected(const CameraRecord &record) const;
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
