#pragma once

#include <stdint.h>

// How long an upload's first bytes wait for the radio to go quiet (link closed,
// scan stopped); past it the upload is refused, never written over a live
// radio. Covers the central's 500 ms release and a missed acknowledgement.
const uint32_t kUpdateQuietAllowanceMs = 3000;

enum class UpdateQuiet : uint8_t
{
    Waiting, // ask again
    Ready,
    Late, // the allowance is spent and the radio still busy
};

// waitedMs after the first ask; quiet at any moment within the allowance is in
// time.
inline UpdateQuiet updateQuietAfter(uint32_t waitedMs, bool radioQuiet)
{
    if (radioQuiet)
    {
        return UpdateQuiet::Ready;
    }
    return waitedMs < kUpdateQuietAllowanceMs ? UpdateQuiet::Waiting : UpdateQuiet::Late;
}
