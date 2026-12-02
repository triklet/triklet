#pragma once

#include "ConfigGates.h"
#include "SnapshotStore.h"

// What a bridge in service holds: both keys of both documents valid, so a
// load reads Ok rather than Degraded. Two commits per store, so both keys hold
// a generation whatever the storage held before. For a suite or a harness to
// put a store into that state through the shipped commit; the product never
// calls it. False if any commit was refused.
inline bool seedInService(const PairSet &paired, const ConfigDocument &doc)
{
    PairStore pairs(kPairKeyA, kPairKeyB);
    ConfigStore configs(kConfigKeyA, kConfigKeyB);
    const ConfigAgainstPaired gate = {&paired, nullptr};
    for (int i = 0; i < 2; i++)
    {
        if (!pairs.commit(paired, PairValidate::check).ok() || !configs.commit(doc, gate).ok())
        {
            return false;
        }
    }
    return true;
}
