#pragma once

#include "BlobStore.h"
#include "BridgeIdentity.h"
#include "KeyStore.h"

// Erases configuration, then pairing records, then bonds, then writes a new
// identity. Not a transaction: each step leaves a bridge the normal load rules
// start, and running again finishes the job. Bonds go after the records so an
// interruption leaves orphan bonds (deleted at load), not records whose bonds
// are gone. The identity is written last, over the old record, so a stop keeps
// the current address rather than falling back to the factory one. Sends
// nothing; the caller restarts.
class FactoryReset
{
public:
    // False at the first step that did not land. `held` is the address
    // presented now, most significant octet first; `entropy` seeds the new
    // identity.
    static bool run(const uint8_t held[kIdentityAddressBytes], const uint8_t entropy[kIdentityEntropyBytes]);
};
