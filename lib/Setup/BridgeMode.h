#pragma once

#include <stdint.h>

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

inline bool bridgeModeMayEnter(BridgeMode from, BridgeMode to)
{
    return (from == BridgeMode::Boot && to == BridgeMode::Run) ||
           (from == BridgeMode::Run && to == BridgeMode::Setup);
}
