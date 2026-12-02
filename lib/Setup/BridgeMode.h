#pragma once

#include <stdint.h>

// The bridge's operating states. BOOT is where setup() starts and is left once,
// for RUN; SETUP is reached from RUN alone, and leaving it is a restart -- BOOT
// again, not a transition anything here makes.
enum class BridgeMode : uint8_t
{
    Boot,
    Run,
    Setup,
};

inline const char *bridgeModeName(BridgeMode m)
{
    switch (m)
    {
    case BridgeMode::Boot:
        return "Boot";
    case BridgeMode::Run:
        return "Run";
    case BridgeMode::Setup:
        return "Setup";
    }
    return "?";
}

// The only two transitions the bridge makes without restarting.
inline bool bridgeModeMayEnter(BridgeMode from, BridgeMode to)
{
    return (from == BridgeMode::Boot && to == BridgeMode::Run) ||
           (from == BridgeMode::Run && to == BridgeMode::Setup);
}
