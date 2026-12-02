#pragma once

#include <stdint.h>

// A connect is up to kDialsPerConnect dials. "Not established" (HCI 0x3E) is
// the controller giving up after six connection events, not an absent camera,
// so it is redialled within the first dial's bound. Any other failure is final.

// NimBLE's HCI error base (0x200) + 0x3E.
static const int kDialNotEstablished = 0x23E;

static const uint8_t kDialsPerConnect = 3;

// Seconds for the next dial, or 0 for none. `elapsedMs` is since the first
// dial.
inline uint8_t redialTimeoutS(int lastErr, uint8_t dialsMade, uint32_t elapsedMs, uint8_t boundS)
{
    if (lastErr != kDialNotEstablished || dialsMade >= kDialsPerConnect)
    {
        return 0;
    }
    const uint32_t boundMs = static_cast<uint32_t>(boundS) * 1000;
    return elapsedMs >= boundMs ? 0 : static_cast<uint8_t>((boundMs - elapsedMs) / 1000);
}

// A restart drops the link silently and the camera holds it until the
// supervision timeout; a GoPro dialled before then stops answering until it is
// restarted. So no dial before kBootDialHoldMs after boot.
static const uint32_t kSupervisionTimeoutMs = 2560; // NimBLE's own, never changed
static const uint32_t kBootDialHoldMs = 5000;
static_assert(kBootDialHoldMs > kSupervisionTimeoutMs, "the hold outlasts the timeout the camera waits out");

// How long a dial wanted `sinceBootMs` after boot waits first.
inline uint32_t bootDialWaitMs(uint64_t sinceBootMs)
{
    return sinceBootMs >= kBootDialHoldMs ? 0 : static_cast<uint32_t>(kBootDialHoldMs - sinceBootMs);
}
