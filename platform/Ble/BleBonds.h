#pragma once

#if defined(CB_CAMERA)

#include "CameraBond.h"

class BleBonds
{
public:
    BleBonds();

    bool holds(const BleBond &b);
    uint8_t count();
    bool at(uint8_t index, BleBond &out);

    bool remove(const BleBond &b);

    struct Removal
    {
        uint8_t attempts = 0;
        int8_t rc = 0;
        bool scanActive = false;
        uint16_t pvcyRc = 0;
    };
    const Removal &lastRemoval() const { return last_; }

    void hostStarted();
    void hostStopped();

private:
    const BondList &fresh();
    void readStack();

    bool up_;
    BondList list_;
    Removal last_;
};

BleBonds &bleBonds();

#endif
