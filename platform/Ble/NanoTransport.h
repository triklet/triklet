#pragma once

// Osmo Nano link on the camera task; filters notifications to NanoDriver's
// frames.

#if defined(CB_CAMERA)

#include <stdint.h>

#include "BleTransport.h"
#include "DjiGatt.h"
#include "NanoDriver.h"

class NanoTransport : public BleTransport
{
public:
    NanoTransport(BleCentral &central, NanoDriver &driver);

private:
    NanoDriver &nano_;
    bool subscribe() override;
    bool writeFrame(uint8_t channel, const uint8_t *frame, uint8_t n) override;
    void endTransport() override;
    void onNotify(const uint8_t *data, size_t len);

    DjiGatt gatt_;
};

#endif // CB_CAMERA
