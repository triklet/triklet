#pragma once

#include <stdint.h>

#include "BleScanPolicy.h"

static const uint16_t kScanIntervalMs = 100;
static const uint16_t kSetupScanWindowMs = 30;

inline bool policyWhitelists(BlePolicy p)
{
    return p == BlePolicy::RunListen || p == BlePolicy::StatusScan;
}

inline uint16_t policyWindowMs(BlePolicy p)
{
    return policySetup(p) ? kSetupScanWindowMs : kScanIntervalMs;
}
