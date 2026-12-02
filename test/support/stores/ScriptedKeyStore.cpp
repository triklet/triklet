#include "ScriptedKeyStore.h"

#include <string.h>

ScriptedKeyStore keys;

bool keyStoreHolds(const uint8_t *bond, uint8_t len)
{
    keys.asked++;
    return keys.holds(bond, len);
}

uint8_t keyStoreCount()
{
    keys.asked++;
    return keys.bondCount();
}

bool keyStoreAt(uint8_t index, uint8_t *bond, uint8_t &len)
{
    keys.asked++;
    return keys.bondAt(index, bond, len);
}

bool keyStoreRemove(const uint8_t *bond, uint8_t len)
{
    keys.asked++;
    return keys.removeBond(bond, len);
}

ScriptedKeyStore::ScriptedKeyStore()
    : asked(0), bonds(), count(0), refuseNextRemove(false) {}

int8_t ScriptedKeyStore::indexOf(const uint8_t *bond, uint8_t len) const
{
    if (bond == nullptr || len == 0)
    {
        return -1;
    }
    for (uint8_t i = 0; i < count; i++)
    {
        if (bonds[i].len == len && memcmp(bonds[i].bytes, bond, len) == 0)
        {
            return (int8_t)i;
        }
    }
    return -1;
}

bool ScriptedKeyStore::add(const uint8_t *bond, uint8_t len)
{
    if (count >= kMaxBonds || bond == nullptr || len == 0 || len > kCameraBondBytes)
    {
        return false;
    }
    bonds[count].len = len;
    memcpy(bonds[count].bytes, bond, len);
    count++;
    return true;
}

void ScriptedKeyStore::failNextRemove()
{
    refuseNextRemove = true;
}

bool ScriptedKeyStore::holds(const uint8_t *bond, uint8_t len) const
{
    return indexOf(bond, len) >= 0;
}

uint8_t ScriptedKeyStore::bondCount() const
{
    return count;
}

bool ScriptedKeyStore::bondAt(uint8_t index, uint8_t *bond, uint8_t &len) const
{
    if (index >= count || bond == nullptr || len < bonds[index].len)
    {
        return false;
    }
    len = bonds[index].len;
    memcpy(bond, bonds[index].bytes, len);
    return true;
}

bool ScriptedKeyStore::removeBond(const uint8_t *bond, uint8_t len)
{
    if (refuseNextRemove)
    {
        refuseNextRemove = false;
        return false;
    }
    const int8_t at = indexOf(bond, len);
    if (at < 0)
    {
        return false;
    }
    // COMPACTING rather than blanking: the enumeration shifts under a removal,
    // which is what a real bond list does and what the caller has to survive.
    for (uint8_t i = (uint8_t)at; (uint8_t)(i + 1) < count; i++)
    {
        bonds[i] = bonds[i + 1];
    }
    count--;
    return true;
}
