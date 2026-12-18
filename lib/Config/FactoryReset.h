#pragma once

#include "BlobStore.h"
#include "BridgeIdentity.h"
#include "KeyStore.h"

class FactoryReset
{
public:
    static bool run(const uint8_t held[kIdentityAddressBytes], const uint8_t entropy[kIdentityEntropyBytes]);
};
