#pragma once

#include <stdint.h>

#include "BlobKeys.h"
#include "BlobStore.h"

// The address the bridge presents to cameras when it is not the factory one.
// Written by Factory Reset; survives restarts, updates and Reset Configuration.
// No record, or one that does not decode, means the factory address.
//
// The address is the whole identity because the bridge distributes no identity
// resolving key (BleCentral::begin).
static const uint8_t kIdentityAddressBytes = 6;

struct BridgeIdentity
{
    uint8_t address[kIdentityAddressBytes]; // most significant octet first

    BridgeIdentity()
        : address() {}
};

static const uint8_t kIdentityEntropyBytes = kIdentityAddressBytes;

class IdentityRecord
{
public:
    // Never the one `held` names. Locally administered unicast; the last octet
    // stays off the bottom of its range so a platform deriving radio addresses
    // by a small offset need not borrow from the octet above.
    static BridgeIdentity choose(const uint8_t held[kIdentityAddressBytes],
                                 const uint8_t entropy[kIdentityEntropyBytes]);

    static bool load(BridgeIdentity &out);

    // True when the record landed and reads back as written.
    static bool store(const BridgeIdentity &identity);
};
