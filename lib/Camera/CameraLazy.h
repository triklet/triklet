#pragma once

#include <stdint.h>

// Decided by ActiveCamera. None: connected, connecting, or about to connect.
enum class CameraLazy : uint8_t
{
    None,
    Standby, // read asleep (or not yet read) and deliberately not connected: STBY
    Waking,  // a carried Record press is waiting on its connect: WAKE
    Unheard, // link-less and not heard: OFFLINE, as any camera without a link
};

// The Status card's name for it, or null where the truth's own state stands.
inline const char *cameraLazyName(CameraLazy s)
{
    switch (s)
    {
    case CameraLazy::Standby:
        return "Standby";
    case CameraLazy::Waking:
        return "Waking";
    case CameraLazy::None:
    case CameraLazy::Unheard:
        break;
    }
    return nullptr;
}
