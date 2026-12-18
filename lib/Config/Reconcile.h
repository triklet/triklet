#pragma once

#include <stdint.h>

#include "ConfigDocument.h"
#include "KeyStore.h"

struct Reconciliation
{
    uint8_t orphanBonds;
    uint8_t bondsRemoved;
    uint8_t entriesDropped;
    uint8_t entriesRebuilt;
    uint8_t integrity;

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
    static Reconciliation run(const PairSet &paired, ConfigDocument &config);

    static Reconciliation entries(const PairSet &paired, ConfigDocument &config);

    static void orphans(const PairSet &paired, Reconciliation &out);

    static uint8_t integrity(const PairSet &paired);

    static void bonds(const PairSet &paired, Reconciliation &out);
};
