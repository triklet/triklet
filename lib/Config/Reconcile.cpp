#include "Reconcile.h"

#include <string.h>

#include "ConfigDefaults.h"

namespace
{

bool sameBond(const uint8_t *a, uint8_t aLen, const uint8_t *b, uint8_t bLen)
{
    return aLen == bLen && aLen != 0 && memcmp(a, b, aLen) == 0;
}

bool pairedNamesBond(const PairSet &paired, const uint8_t *bond, uint8_t len)
{
    for (uint8_t i = 0; i < kCameraSlots; i++)
    {
        const PairRecord &r = paired.records[i];
        if (r.used() && sameBond(r.bond, r.bondLen, bond, len))
        {
            return true;
        }
    }
    return false;
}

void renumber(ConfigDocument &config, uint8_t rebuiltMask)
{
    uint8_t next = 1;
    for (uint8_t rank = 1; rank <= kCameraSlots; rank++)
    {
        for (uint8_t i = 0; i < kCameraSlots; i++)
        {
            CameraConfig &c = config.cameras[i];
            if (c.used() && (rebuiltMask & (uint8_t)(1u << i)) == 0 && c.priorityRank == rank)
            {
                c.priorityRank = next++;
            }
        }
    }
    for (uint8_t i = 0; i < kCameraSlots; i++)
    {
        if ((rebuiltMask & (uint8_t)(1u << i)) != 0)
        {
            config.cameras[i].priorityRank = next++;
        }
    }
}

} // namespace

Reconciliation Reconcile::entries(const PairSet &paired, ConfigDocument &config)
{
    Reconciliation out;
    uint8_t rebuiltMask = 0;

    for (uint8_t i = 0; i < kCameraSlots; i++)
    {
        CameraConfig &c = config.cameras[i];
        if (!paired.records[i].used() && c.used())
        {
            c = CameraConfig();
            out.entriesDropped++;
        }
    }
    for (uint8_t i = 0; i < kCameraSlots; i++)
    {
        const PairRecord &r = paired.records[i];
        CameraConfig &c = config.cameras[i];
        if (r.used() && !c.used())
        {
            c = ConfigDefaults::makeCamera(r.slot, config);
            rebuiltMask = (uint8_t)(rebuiltMask | (uint8_t)(1u << i));
            out.entriesRebuilt++;
        }
    }
    if (out.configChanged())
    {
        renumber(config, rebuiltMask);
    }
    return out;
}

void Reconcile::orphans(const PairSet &paired, Reconciliation &out)
{
    for (uint8_t i = keyStoreCount(); i-- > 0;)
    {
        uint8_t bond[kCameraBondBytes];
        uint8_t len = (uint8_t)sizeof(bond);
        if (!keyStoreAt(i, bond, len))
        {
            continue;
        }
        if (pairedNamesBond(paired, bond, len))
        {
            continue;
        }
        out.orphanBonds++;
        if (keyStoreRemove(bond, len))
        {
            out.bondsRemoved++;
        }
    }
}

Reconciliation Reconcile::run(const PairSet &paired, ConfigDocument &config)
{
    Reconciliation out = entries(paired, config);
    bonds(paired, out);
    return out;
}

void Reconcile::bonds(const PairSet &paired, Reconciliation &out)
{
    out.orphanBonds = 0;
    out.bondsRemoved = 0;
    orphans(paired, out);
    out.integrity = integrity(paired);
}

uint8_t Reconcile::integrity(const PairSet &paired)
{
    uint8_t lost = 0;
    for (uint8_t i = 0; i < kCameraSlots; i++)
    {
        const PairRecord &r = paired.records[i];
        if (!r.used())
        {
            continue;
        }
        if (bindKeyHomeFor(r.model) != BindKeyHome::Bridge)
        {
            continue;
        }
        if (!keyStoreHolds(r.bond, r.bondLen))
        {
            lost = (uint8_t)(lost | (uint8_t)(1u << i));
        }
    }
    return lost;
}
