#pragma once

#include <stdint.h>

enum class BlePolicy : uint8_t
{
    Run = 0,
    SetupNormal = 1,
    SetupDiscovery = 2,
    SetupPairing = 3,
    RunListen = 4,
    StatusScan = 5,
    SetupUpdate = 6,
};

inline bool policyScans(BlePolicy p)
{
    return p != BlePolicy::SetupPairing && p != BlePolicy::SetupUpdate;
}
inline bool policyActive(BlePolicy p)
{
    return p == BlePolicy::SetupDiscovery || p == BlePolicy::RunListen || p == BlePolicy::StatusScan;
}
inline bool policySetup(BlePolicy p)
{
    return p != BlePolicy::Run && p != BlePolicy::RunListen;
}

inline bool scanRuns(BlePolicy p, bool nothingToHear)
{
    return policyScans(p) && (policyActive(p) || !nothingToHear);
}
