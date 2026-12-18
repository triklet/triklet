#include "bridgeRestart.h"

#include "BoardRestart.h"

namespace
{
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
