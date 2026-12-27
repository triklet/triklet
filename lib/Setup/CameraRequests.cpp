#include "CameraRequests.h"

SetupRefusal CameraRequests::startDiscovery(bool functionOn, const CameraSet &set, CameraScan &scan, uint32_t now)
{
    if (!functionOn)
    {
        return SetupRefusal::CameraFunctionOff;
    }
    if (set.full())
    {
        return SetupRefusal::SetFull;
    }
    return scan.startDiscovery(set.slots(), kCameraSlots, now) ? SetupRefusal::None : SetupRefusal::NotScanning;
}

SetupRefusal CameraRequests::pair(bool functionOn, CameraScan &scan, Pairing &pairing, const BleBond &bond, uint32_t now)
{
    DiscoveryCandidate c;
    if (!functionOn)
    {
        return SetupRefusal::CameraFunctionOff;
    }
    if (!scan.selectCandidate(bond, c))
    {
        return SetupRefusal::NotInList;
    }
    switch (pairing.start(c, now))
    {
    case PairingStart::Started:
        return SetupRefusal::None;
    case PairingStart::Busy:
        return SetupRefusal::Busy;
    case PairingStart::SetFull:
        return SetupRefusal::SetFull;
    case PairingStart::NotServed:
        return SetupRefusal::NotServed;
    case PairingStart::KeyStoreFull:
        return SetupRefusal::KeyStoreFull;
    case PairingStart::SetUnread:
        return SetupRefusal::SetUnread;
    }
    return SetupRefusal::NotServed;
}

CommitResult CameraRequests::remove(ConfigRuntime &runtime, ActiveCamera &active, CameraSet &set, uint8_t slot)
{
    if (slot != 0 && active.activeSlot() == slot)
    {
        active.clearActive();
    }
    const CommitResult r = runtime.removeCamera(slot);
    if (r.ok())
    {
        set.removeSlot(slot);
    }
    return r;
}
