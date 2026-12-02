#include "FactoryReset.h"

#include <initializer_list>

#include "ConfigDocument.h"
#include "SnapshotStore.h"

bool FactoryReset::run(const uint8_t held[kIdentityAddressBytes], const uint8_t entropy[kIdentityEntropyBytes])
{
    for (uint8_t key : {kConfigKeyA, kConfigKeyB, kPairKeyA, kPairKeyB, kDetailsKey})
    {
        if (!blobErase(key))
        {
            return false;
        }
    }

    // The order may change under a removal (KeyStore.h): ask for the first bond
    // each time.
    while (keyStoreCount() != 0)
    {
        uint8_t bond[kCameraBondBytes];
        uint8_t len = (uint8_t)sizeof bond;
        if (!keyStoreAt(0, bond, len) || !keyStoreRemove(bond, len))
        {
            return false;
        }
    }
    return IdentityRecord::store(IdentityRecord::choose(held, entropy));
}
