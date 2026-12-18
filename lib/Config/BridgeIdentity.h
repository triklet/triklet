#pragma once

#include <stdint.h>

#include "BlobKeys.h"
#include "BlobStore.h"

static const uint8_t kIdentityAddressBytes = 6;

struct BridgeIdentity
{
    uint8_t address[kIdentityAddressBytes];

    BridgeIdentity()
        : address() {}
};

static const uint8_t kIdentityEntropyBytes = kIdentityAddressBytes;

class IdentityRecord
{
public:
    static BridgeIdentity choose(const uint8_t held[kIdentityAddressBytes],
                                 const uint8_t entropy[kIdentityEntropyBytes]);

    static bool load(BridgeIdentity &out);

    static bool store(const BridgeIdentity &identity);
};
