#pragma once

#include <stdint.h>

static const int kDialNotEstablished = 0x23E;

static const uint8_t kDialsPerConnect = 3;

inline uint8_t redialTimeoutS(int lastErr, uint8_t dialsMade, uint32_t elapsedMs, uint8_t boundS)
{
    if (lastErr != kDialNotEstablished || dialsMade >= kDialsPerConnect)
    {
        return 0;
    }
    const uint32_t boundMs = static_cast<uint32_t>(boundS) * 1000;
    return elapsedMs >= boundMs ? 0 : static_cast<uint8_t>((boundMs - elapsedMs) / 1000);
}

static const uint32_t kSupervisionTimeoutMs = 2560;
static const uint32_t kBootDialHoldMs = 5000;
static_assert(kBootDialHoldMs > kSupervisionTimeoutMs, "the hold outlasts the timeout the camera waits out");

inline uint32_t bootDialWaitMs(uint64_t sinceBootMs)
{
    return sinceBootMs >= kBootDialHoldMs ? 0 : static_cast<uint32_t>(kBootDialHoldMs - sinceBootMs);
}
