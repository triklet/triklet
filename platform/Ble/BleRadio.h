#pragma once

#include <stdint.h>

#include "BleScanPolicy.h"

// Detection scan timing, shared by every driver: the duty belongs to the radio.
// RUN receives continuously. SETUP runs 30 %, since the AP, a client and a
// continuous scan together cannot keep a TCP connection alive.
//
// Milliseconds: setInterval() and setWindow() divide by 0.625 themselves.
static const uint16_t kScanIntervalMs = 100;
static const uint16_t kSetupScanWindowMs = 30; // a 30 % receive duty in SETUP

// These policies scan actively, so membership is filtered by the controller's
// whitelist: a software filter would send scan requests to every advertiser in
// range, not just paired cameras.
inline bool policyWhitelists(BlePolicy p)
{
    return p == BlePolicy::RunListen || p == BlePolicy::StatusScan;
}

// The whole interval in RUN, 30 % otherwise (status scan included). Read at
// each scan start.
inline uint16_t policyWindowMs(BlePolicy p)
{
    return policySetup(p) ? kSetupScanWindowMs : kScanIntervalMs;
}
