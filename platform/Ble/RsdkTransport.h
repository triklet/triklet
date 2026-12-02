#pragma once

// Osmo Action 6 link on the camera task; the walker skips interleaved DUML
// frames.

#if defined(CB_CAMERA)

#include <stdint.h>

#include "BleTransport.h"
#include "DjiGatt.h"
#include "RsdkDriver.h"

class RsdkTransport : public BleTransport
{
public:
    RsdkTransport(BleCentral &central, RsdkDriver &driver);

private:
    RsdkDriver &rsdk_;
    bool subscribe() override;
    bool writeFrame(uint8_t channel, const uint8_t *frame, uint8_t n) override;
    void endTransport() override;
    void onNotify(const uint8_t *data, size_t len);

    DjiGatt gatt_;
};

#endif // CB_CAMERA
