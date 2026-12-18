#pragma once

#include <stdint.h>

enum class OsdWriteOutcome : uint8_t
{
    Delivered,
    Refused,
    TimedOut,
    Undeliverable,
    Aborted,
};
