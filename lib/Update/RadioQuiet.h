#pragma once

#include <stdint.h>

const uint32_t kUpdateQuietAllowanceMs = 3000;

enum class UpdateQuiet : uint8_t
{
    Waiting,
    Ready,
    Late,
};

inline UpdateQuiet updateQuietAfter(uint32_t waitedMs, bool radioQuiet)
{
    if (radioQuiet)
    {
        return UpdateQuiet::Ready;
    }
    return waitedMs < kUpdateQuietAllowanceMs ? UpdateQuiet::Waiting : UpdateQuiet::Late;
}
