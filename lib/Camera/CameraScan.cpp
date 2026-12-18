#include "CameraScan.h"

CameraScan::CameraScan(const CameraDrivers &drivers)
    : drivers_(drivers), setup_(false), pairing_(false), nothingToHear_(true), wantListen_(false), statusScan_(false), updating_(false), lastPass_(0), seen_(),
      discovery_()
{
}

void CameraScan::setPass(const CameraScanFacts &f)
{
    if (f.gated)
    {
        nothingToHear_ = true;
        wantListen_ = false;
        statusScan_ = false;
        return;
    }
    nothingToHear_ = f.count == 0 || !f.windowOpen;
    wantListen_ = f.wantsActiveReadiness;
    statusScan_ = f.lazy && f.count != 0 && !f.windowOpen;
}

BlePolicy CameraScan::policy() const
{
    if (updating_)
    {
        return BlePolicy::SetupUpdate;
    }
    if (!setup_ && wantListen_)
    {
        return BlePolicy::RunListen;
    }
    if (setup_ && pairing_)
    {
        return BlePolicy::SetupPairing;
    }
    if (setup_ && discovery_.scanning())
    {
        return BlePolicy::SetupDiscovery;
    }
    if (statusScan_)
    {
        return BlePolicy::StatusScan;
    }
    return setup_ ? BlePolicy::SetupNormal : BlePolicy::Run;
}

BleScan CameraScan::want() const
{
    BleScan want;
    want.policy = policy();
    want.runs = scanRuns(want.policy, nothingToHear_);
    want.setup = setup_;
    seen_.bonds(want.watched);
    return want;
}

void CameraScan::hear(const BleAdvert &a)
{
    AdvertFacts facts;
    uint16_t services[kAdvertServices];
    facts.bond = a.bond;
    facts.rssi = a.rssi;
    readAdvertPayload(a.payload, a.len, facts, services, kAdvertServices);

    discovery_.offer(drivers_, facts);
    seen_.note(a.bond, a.ms, drivers_.advertReadiness(facts));
}

bool CameraScan::startDiscovery(const CameraRecord *records, uint8_t count, uint32_t now)
{
    if (!setup_ || !policyScans(policy()))
    {
        return false;
    }
    return discovery_.start(records, count, now);
}

uint32_t CameraScan::msSinceAdvertised(const CameraRecord &record, uint32_t now) const
{
    BleBond b;
    if (!BleBond::unpack(record, b))
    {
        return SeenTable::kNever;
    }
    return seen_.msSince(b, now);
}

CameraReadiness CameraScan::readiness(const CameraRecord &record) const
{
    BleBond b;
    if (!BleBond::unpack(record, b))
    {
        return CameraReadiness::Unknown;
    }
    return seen_.readiness(b);
}

SeenTable::Reading CameraScan::seenReading(const CameraRecord &record, uint32_t now) const
{
    BleBond b;
    if (!BleBond::unpack(record, b))
    {
        return SeenTable::Reading();
    }
    return seen_.reading(b, now);
}

bool CameraScan::connected(const CameraRecord &record) const
{
    return drivers_.holds(record);
}
