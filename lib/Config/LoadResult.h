#pragma once

#include <stdint.h>

enum class LoadResult : uint8_t
{
    Ok,
    Degraded,
    Reset,
    Blank,
};
