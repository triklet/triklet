#pragma once

#if defined(CB_CAMERA)

#include <stdint.h>

#include <NimBLEDevice.h>

#include "CameraLinkDiag.h"

class DjiGatt
{
public:
    bool open(NimBLEClient *client, CameraLinkDiag &diag, const NimBLERemoteCharacteristic::notify_callback &onNotify);
    void close() { write_ = notify_ = nullptr; }

    bool write(const uint8_t *frame, uint8_t n);

    NimBLERemoteCharacteristic *notifyCharacteristic() const { return notify_; }

private:
    NimBLERemoteCharacteristic *write_ = nullptr;
    NimBLERemoteCharacteristic *notify_ = nullptr;
};

#endif
