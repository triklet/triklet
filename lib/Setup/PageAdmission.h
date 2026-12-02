#pragma once

#include <stddef.h>

// What becomes of a request for a page file. One file's body is in flight at a
// time: each holds its own send buffers until the phone acks them, so files
// sent side by side add up, and a guard tested on each one's arrival lets them
// all through together. A request that arrives behind another waits its turn,
// in order; one that cannot wait, or is short of heap when its turn comes, is
// told the page is busy, unless it is a caller's file that cannot be retried
// (a script the page asked for), which is sent regardless.
enum class PageAdmit : unsigned char
{
    Send,
    Wait,
    Busy,
};

// `ahead`: a body in flight, or a request already waiting. `waiting`: how many
// wait, of `capacity`. `heapShort`: the guard's test failed. `mayRefuse`: the
// request may be answered busy.
inline PageAdmit pageAdmit(bool ahead, size_t waiting, size_t capacity, bool heapShort, bool mayRefuse)
{
    if (ahead)
    {
        if (waiting < capacity)
        {
            return PageAdmit::Wait;
        }
        return mayRefuse ? PageAdmit::Busy : PageAdmit::Send;
    }
    return heapShort && mayRefuse ? PageAdmit::Busy : PageAdmit::Send;
}
