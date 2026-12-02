#pragma once

#include <stdint.h>

#include "BridgeIdentity.h"

// The recorded identity is applied as the processor's base address before any
// radio starts, so the own-address type stays public. The Setup network's
// hardware address derives from the same base and moves with it.

// Before the radio. No usable record: the factory identity stays.
void identityBegin();

// Erases both snapshots and every bond, then records a new identity for the
// next start, seeded from the address held now and the hardware RNG. The RNG is
// random only while a radio is up, as in SETUP, so call this only then. Documents
// in memory go stale and the radio keeps its identity; the caller restarts on
// true. False when partly erased; calling again finishes it.
bool identityFactoryReset();
