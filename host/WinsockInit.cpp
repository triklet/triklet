#include "WinsockInit.h"

#if defined(_WIN32)

#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>

namespace
{
// The whole process's count, and the reason this is not a member of either
// socket class. Single-threaded by construction: the harness opens its ports
// from main() before it starts pumping, and closes them after it stops.
int gRefs = 0;
} // namespace

bool cbWinsockAcquire()
{
    if (gRefs == 0)
    {
        WSADATA d;
        if (WSAStartup(MAKEWORD(2, 2), &d) != 0)
        {
            return false;
        }
    }
    gRefs++;
    return true;
}

void cbWinsockRelease()
{
    if (gRefs > 0 && --gRefs == 0)
    {
        WSACleanup();
    }
}

#else

// Nothing to start and nothing to tear down. Defined rather than #if'd at every
// call site so the socket code reads the same on both platforms.
bool cbWinsockAcquire()
{
    return true;
}
void cbWinsockRelease() {}

#endif
