#pragma once

#include <stddef.h>

enum class PageAdmit : unsigned char
{
    Send,
    Wait,
    Busy,
};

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
