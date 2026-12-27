#pragma once

#include "ConfigGates.h"
#include "SnapshotStore.h"

inline bool seedInService(const PairSet &paired, const ConfigDocument &doc)
{
    PairStore pairs(kPairKeyA, kPairKeyB);
    ConfigStore configs(kConfigKeyA, kConfigKeyB);
    const ConfigAgainstPaired gate = {&paired, nullptr, ControlSample::kMaxAux};
    for (int i = 0; i < 2; i++)
    {
        if (!pairs.commit(paired, PairValidate::check).ok() || !configs.commit(doc, gate).ok())
        {
            return false;
        }
    }
    return true;
}

inline bool placeJunk(uint8_t key)
{
    const uint8_t junk[16] = {0};
    return blobWrite(key, junk, sizeof(junk));
}

inline PairSet onePairedGoPro()
{
    PairSet s;
    PairRecord &r = s.records[0];
    r.slot = 1;
    r.model = CameraModel::GoPro;
    r.bondLen = kCameraBondBytes;
    for (uint8_t i = 0; i < kCameraBondBytes; i++)
    {
        r.bond[i] = (uint8_t)(0xB0 + i);
    }
    return s;
}
