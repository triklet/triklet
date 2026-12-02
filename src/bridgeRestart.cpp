#include "bridgeRestart.h"

#include "BoardRestart.h"

namespace
{

// Cause to restart: the request's answer and one snapshot publication leave in
// this time. ExpressLRS allows 200 ms for its answer alone; the page here also
// reads the 5 Hz channel.
const uint32_t kRestartAfterMs = 1000;

} // namespace

void bridgeRestartPump(bool due, uint32_t now)
{
    static bool seen = false;
    static uint32_t at = 0;
    if (!seen)
    {
        seen = due;
        at = now;
        return;
    }
    if (now - at >= kRestartAfterMs)
    {
        boardRestart();
    }
}
