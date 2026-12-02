#include "KeyStore.h"

// Config's key store on the real stack: the bonds NimBLE keeps in its own NVS
// namespace. It holds nothing of its own; every answer comes through BleBonds.
// BleCentral::begin() runs before the configuration loads, because the load's
// reconciliation needs a reading to exist.

#if defined(CB_CAMERA)

#include "BleBonds.h"

bool keyStoreHolds(const uint8_t *bond, uint8_t len)
{
    BleBond b;
    return BleBond::unpack(bond, len, b) && bleBonds().holds(b);
}

uint8_t keyStoreCount()
{
    return bleBonds().count();
}

bool keyStoreAt(uint8_t index, uint8_t *bond, uint8_t &len)
{
    BleBond b;
    if (bond == nullptr || len < kCameraBondBytes || !bleBonds().at(index, b))
    {
        return false;
    }
    len = b.pack(bond);
    return true;
}

bool keyStoreRemove(const uint8_t *bond, uint8_t len)
{
    BleBond b;
    return BleBond::unpack(bond, len, b) && bleBonds().remove(b);
}

#endif // CB_CAMERA
