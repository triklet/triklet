#pragma once

// DJI's GATT: service fff0, fff4 notifications, fff5 writes without response.
// Shared by both DJI transports; each keeps its own notification walker.

#if defined(CB_CAMERA)

#include <stdint.h>

#include <NimBLEDevice.h>

#include "CameraLinkDiag.h"

class DjiGatt
{
public:
    // `onNotify` runs on the host task. False, counted, when either is missing.
    bool open(NimBLEClient *client, CameraLinkDiag &diag, const NimBLERemoteCharacteristic::notify_callback &onNotify);
    void close() { write_ = notify_ = nullptr; }

    // False only when the stack would not queue it; the answer arrives on fff4.
    bool write(const uint8_t *frame, uint8_t n);

    // For the Nano's prime write.
    NimBLERemoteCharacteristic *notifyCharacteristic() const { return notify_; }

private:
    NimBLERemoteCharacteristic *write_ = nullptr;
    NimBLERemoteCharacteristic *notify_ = nullptr;
};

#endif // CB_CAMERA
