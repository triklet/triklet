#pragma once

#include <string.h>

#include <NimBLEDevice.h>

#include "CameraBond.h"

inline BleBond bondOf(const NimBLEAddress &a)
{
    BleBond b;
    memcpy(b.addr, a.getVal(), 6);
    b.type = a.getType();
    return b;
}

inline NimBLEAddress addrOf(const BleBond &b)
{
    ble_addr_t native;
    native.type = b.type;
    memcpy(native.val, b.addr, 6);
    return NimBLEAddress(native);
}
