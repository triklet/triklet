#pragma once

#include <stdint.h>

enum class CameraLazy : uint8_t
{
    None,
    Standby,
    Waking,
    Unheard,
};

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
