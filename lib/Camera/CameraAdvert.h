#pragma once

#include <stdint.h>

#include "CameraBond.h"

struct AdvertFacts
{
    BleBond bond;
    int8_t rssi;
    const uint8_t *mfr;
    uint8_t mfrLen;
    const char *name;
    uint8_t nameLen;
    const uint16_t *services;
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

inline bool advertCompanyIs(const uint8_t *md, uint8_t len, uint8_t idLo, uint8_t idHi)
{
    return md != nullptr && len >= 2 && md[0] == idLo && md[1] == idHi;
}
