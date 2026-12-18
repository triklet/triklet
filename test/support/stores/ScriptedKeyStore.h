#pragma once

#include <stdint.h>

#include "CameraSet.h"
#include "KeyStore.h"

class ScriptedKeyStore
{
public:
    static const uint8_t kMaxBonds = 2 * kCameraSlots;

    ScriptedKeyStore();

    bool holds(const uint8_t *bond, uint8_t len) const;
    uint8_t bondCount() const;
    bool bondAt(uint8_t index, uint8_t *bond, uint8_t &len) const;
    bool removeBond(const uint8_t *bond, uint8_t len);

    bool add(const uint8_t *bond, uint8_t len);

    void failNextRemove();

    uint16_t asked;

private:
    struct Bond
    {
        uint8_t bytes[kCameraBondBytes];
        uint8_t len;

        Bond()
            : bytes(), len(0) {}
    };

    int8_t indexOf(const uint8_t *bond, uint8_t len) const;

    Bond bonds[kMaxBonds];
    uint8_t count;
    bool refuseNextRemove;
};

extern ScriptedKeyStore keys;
