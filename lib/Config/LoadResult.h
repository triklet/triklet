#pragma once

#include <stdint.h>

enum class LoadResult : uint8_t
{
    Ok,
    Degraded,
    Reset, // something was held and none of it is usable
    Blank, // neither key has ever held anything: a new bridge, not a loss
};
