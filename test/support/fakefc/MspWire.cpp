#include "MspWire.h"

#include <string.h>

#include "MspWireFc.h"

MspWire mspWire;

void MspWire::push(const uint8_t *data, size_t len)
{
    // MspClient returns as soon as it has a whole frame, so undrained bytes are
    // normal. Without compaction the queue only ever grows and a run of
    // back-to-back transactions walks off the end of it.
    if (inNext > 0)
    {
        memmove(in, in + inNext, inLen - inNext);
        inLen -= inNext;
        inNext = 0;
    }
    if (inLen + len > sizeof(in))
    {
        return;
    }
    memcpy(in + inLen, data, len);
    inLen += (uint16_t)len;
}

bool mspPortWrite(const uint8_t *data, uint8_t len)
{
    if (mspWire.fc != nullptr)
    {
        return mspWire.fc->write(data, len);
    }
    if (mspWire.refuse)
    {
        return false;
    }
    const size_t room = sizeof(mspWire.out) - mspWire.outLen;
    const size_t n = len < room ? len : room;
    memcpy(mspWire.out + mspWire.outLen, data, n);
    mspWire.outLen += (uint16_t)n;
    return true;
}

uint8_t mspPortRead(uint8_t *dst, uint8_t max)
{
    const uint16_t waiting = mspWire.inLen - mspWire.inNext;
    const uint8_t n = max < waiting ? max : (uint8_t)waiting;
    memcpy(dst, mspWire.in + mspWire.inNext, n);
    mspWire.inNext += n;
    return n;
}
