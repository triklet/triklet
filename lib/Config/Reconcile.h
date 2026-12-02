#pragma once

#include <stdint.h>

#include "ConfigDocument.h"
#include "KeyStore.h"

// Makes the configuration and the key store agree with PairStore, which is
// authoritative for membership. An interrupted write lands in one of four rows:
//
//   1. a bond no PairRecord names: deleted.
//   2. a CameraConfig with no PairRecord: dropped.
//   3. a PairRecord with no CameraConfig: default entry rebuilt, lowest priority.
//   4. a PairRecord whose bond is gone: PairingIntegrity on that slot.
//
// Nothing is committed; rows 2 and 3 land with the next ConfigStore commit.
struct Reconciliation
{
    uint8_t orphanBonds;    // row 1: bonds no PairRecord named
    uint8_t bondsRemoved;   // row 1: of those, the ones the key store let go
    uint8_t entriesDropped; // row 2
    uint8_t entriesRebuilt; // row 3
    uint8_t integrity;      // row 4: one bit per slot, slot 1 in bit 0

    Reconciliation()
        : orphanBonds(0), bondsRemoved(0), entriesDropped(0), entriesRebuilt(0), integrity(0)
    {
    }

    bool integrityLost(uint8_t slot) const
    {
        if (slot == 0 || slot > kCameraSlots)
        {
            return false;
        }
        return (integrity & (uint8_t)(1u << (slot - 1))) != 0;
    }

    bool configChanged() const { return entriesDropped != 0 || entriesRebuilt != 0; }
};

class Reconcile
{
public:
    // Afterwards every configured slot is one `paired` holds. `paired` is never
    // written. Controls are left as stored, so the next commit does not refuse
    // what reconciliation produced.
    static Reconciliation run(const PairSet &paired, ConfigDocument &config);

    // Rows 2 and 3 only; used when pairing adds an entry.
    static Reconciliation entries(const PairSet &paired, ConfigDocument &config);

    // Row 1 only; used when the key store is full during a bind.
    static void orphans(const PairSet &paired, Reconciliation &out);

    // Row 4 only: the slots whose bond the key store no longer holds.
    static uint8_t integrity(const PairSet &paired);

    // Rows 1 and 4, the key store's half. `out` takes this call's row-one
    // counts and row-four bits in place of any it held; rows 2 and 3 are kept.
    static void bonds(const PairSet &paired, Reconciliation &out);
};
