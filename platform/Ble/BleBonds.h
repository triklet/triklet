#pragma once

// The stack's bond store for callers outside the BLE worker. Answers come from
// a list read while the host is up: NimBLE's own lock is gone once the host
// stops. Loop task only.

#if defined(CB_CAMERA)

#include "CameraBond.h"

class BleBonds
{
public:
    BleBonds();

    bool holds(const BleBond &b);
    uint8_t count();
    bool at(uint8_t index, BleBond &out);

    // False before the host starts; the next reconciliation finds the bond
    // again.
    bool remove(const BleBond &b);

    // The last removal, for the bench read-back. rc: BLE_HS_* (0 done);
    // pvcyRc: the resolving list's answer, refused while scanning.
    struct Removal
    {
        uint8_t attempts = 0;
        int8_t rc = 0;
        bool scanActive = false;
        uint16_t pvcyRc = 0;
    };
    const Removal &lastRemoval() const { return last_; }

    // Once the host answers.
    void hostStarted();

private:
    const BondList &fresh();
    void readStack();

    bool up_;
    BondList list_;
    Removal last_;
};

BleBonds &bleBonds();

#endif // CB_CAMERA
