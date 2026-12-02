#include "Reconcile.h"

#include <string.h>

#include "ConfigDefaults.h"

namespace
{

bool sameBond(const uint8_t *a, uint8_t aLen, const uint8_t *b, uint8_t bLen)
{
    return aLen == bLen && aLen != 0 && memcmp(a, b, aLen) == 0;
}

// The first row's whole question, asked of each bond the key store holds.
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

// Validation requires used ranks to be exactly 1..N, so a drop or rebuild must
// renumber (run()'s post-condition). Survivors keep their order; a rebuilt
// entry sorts after them: a defaulted camera gets the lowest priority, the
// largest rank.
void renumber(ConfigDocument &config, uint8_t rebuiltMask)
{
    // Survivors first: validation makes ranks unique and at most kCameraSlots,
    // so walking them and handing out the next number compacts to 1..N with no
    // scratch. A number handed out never exceeds the rank scanned, so a
    // renumbered entry is not picked up again.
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
    // Then the rebuilt entries, in slot order, after every survivor.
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

    // Row two, then row three. Both arrays are keyed by slot, so a slot's
    // record and entry share an index. Every drop lands before any rebuild, so
    // a rebuilt entry's default name sees only the entries kept.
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
    // The enumeration compacts under a removal, so walk it backward: deleting
    // at i cannot disturb lower indices, where a forward walk would skip a bond
    // per removal. It terminates whatever the backend does with its order; a
    // bond missed is found at the next load.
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
        // A refusing backend leaves the orphan; nothing here fails a load.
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
    // The record stays (only the user removes it) and the
    // slot carries a PairingIntegrity condition: paired and unusable, the fix
    // Remove and pair again. Disjoint from row one, which deletes bonds no
    // record names.
    uint8_t lost = 0;
    for (uint8_t i = 0; i < kCameraSlots; i++)
    {
        const PairRecord &r = paired.records[i];
        if (!r.used())
        {
            continue;
        }
        // Only a camera whose bind material the bridge holds can lose it here
        // (BindKeyHome).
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
