#pragma once

#include <stdint.h>

// The radio's scan policies, exactly one in force. Duty, window and whitelist
// are the central's (platform/Ble/BleRadio.h); discovery stays within Setup's
// 30 % duty.
enum class BlePolicy : uint8_t
{
    Run = 0,            // passive; detection, inside the window
    SetupNormal = 1,    // passive; detection, inside the window
    SetupDiscovery = 2, // active; discovery and detection, one stream
    SetupPairing = 3,   // suspended: the bind has the radio; neither
    RunListen = 4,      // active, whitelisted; the listening period only
    StatusScan = 5,     // active, whitelisted; the status scan, after the window, RUN or SETUP
    SetupUpdate = 6,    // suspended: a firmware update holds the session; neither
};

inline bool policyScans(BlePolicy p)
{
    return p != BlePolicy::SetupPairing && p != BlePolicy::SetupUpdate;
}
inline bool policyActive(BlePolicy p)
{
    return p == BlePolicy::SetupDiscovery || p == BlePolicy::RunListen || p == BlePolicy::StatusScan;
}
// Setup's duty; the transmit level follows the mode (BleScan::setup), not this.
inline bool policySetup(BlePolicy p)
{
    return p != BlePolicy::Run && p != BlePolicy::RunListen;
}

// A passive scan stops when there is nothing to hear: the window closed, an
// empty set, or the camera function off. Active policies run regardless.
inline bool scanRuns(BlePolicy p, bool nothingToHear)
{
    return policyScans(p) && (policyActive(p) || !nothingToHear);
}
