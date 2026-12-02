#pragma once

#include <stdint.h>

#include "CameraBond.h"

// What one advertisement said, as the router hands it over: platform-free, so
// recorded advertisements drive the suite. Pointers are valid for the call.
struct AdvertFacts
{
    BleBond bond;
    int8_t rssi;
    const uint8_t *mfr; // manufacturer data, company id bytes first; null when absent
    uint8_t mfrLen;
    const char *name; // local name, not terminated; null when absent
    uint8_t nameLen;
    const uint16_t *services; // advertised 16-bit service uuids
    uint8_t serviceCount;

    AdvertFacts()
        : bond(), rssi(0), mfr(nullptr), mfrLen(0), name(nullptr), nameLen(0),
          services(nullptr), serviceCount(0) {}

    bool advertises(uint16_t uuid) const
    {
        for (uint8_t i = 0; i < serviceCount; i++)
        {
            if (services[i] == uuid)
            {
                return true;
            }
        }
        return false;
    }
};

// True when a manufacturer-data field, the company id first as NimBLE presents
// it, is the given company's. What follows the id is each protocol's to read.
inline bool advertCompanyIs(const uint8_t *md, uint8_t len, uint8_t idLo, uint8_t idHi)
{
    return md != nullptr && len >= 2 && md[0] == idLo && md[1] == idHi;
}
