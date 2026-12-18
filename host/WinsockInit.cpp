#include "WinsockInit.h"

#if defined(_WIN32)

#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>

namespace
{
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

bool cbWinsockAcquire()
{
    return true;
}
void cbWinsockRelease() {}

#endif
