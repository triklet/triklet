#include "CameraScan.h"

CameraScan::CameraScan(const CameraDrivers &drivers)
    : drivers_(drivers), setup_(false), pairing_(false), nothingToHear_(true), wantListen_(false), statusScan_(false), updating_(false), lastPass_(0), seen_(),
      discovery_()
{
}

void CameraScan::setPass(const CameraScanFacts &f)
{
    // A boot that found the camera function off has nothing to hear,
    // in RUN and SETUP, and asks for no listening or status scan.
    if (f.gated)
    {
        nothingToHear_ = true;
        wantListen_ = false;
        statusScan_ = false;
        return;
    }
    // The scan has something to hear only inside the
    // detection window, which ActiveCamera's first pass opens. Once closed,
    // nothing scans for a paired camera again this power-up, in RUN or SETUP.
    nothingToHear_ = f.count == 0 || !f.windowOpen;
    // The RUN_LISTEN policy: the window opens and closes on
    // ActiveCamera's clock, and the worker must see it close promptly or the
    // scan would go on past the selection's listening period.
    wantListen_ = f.wantsActiveReadiness;
    // The lazy start's status scan: from the window's close, for the rest of
    // the power-up, with the lazy start on. windowOpen reads true until the
    // window has opened, so this cannot start ahead of it.
    statusScan_ = f.lazy && f.count != 0 && !f.windowOpen;
}

BlePolicy CameraScan::policy() const
{
    // Quiet for the update, above every policy. SETUP's by
    // nature: the session that holds an update exists in no other mode.
    if (updating_)
    {
        return BlePolicy::SetupUpdate;
    }
    // RUN_LISTEN is RUN's listening period and nothing else; testing
    // the mode keeps it from outliving SETUP entry.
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
    // The status scan, below every policy above, in either mode.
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
    // A bounded walk of at most kAdvertBytes. The selection's readiness is read
    // for every advertisement, and the table keeps it for a watched one.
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
    // RUN is asked by mode, not policy: the status scan is a RUN policy too.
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
