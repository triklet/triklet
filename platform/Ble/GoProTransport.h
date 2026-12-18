#pragma once

#if defined(CB_CAMERA)

#include <stdint.h>

#include <NimBLEDevice.h>

#include "BleTransport.h"
#include "GoProDriver.h"

class GoProTransport : public BleTransport
{
public:
    GoProTransport(BleCentral &central, GoProDriver &driver);

    void begin() override;

private:
    GoProDriver &gopro_;
    bool subscribe() override;
    bool writeFrame(uint8_t channel, const uint8_t *frame, uint8_t n) override;
    void endTransport() override;
    bool resubscribe() override { return discover(StoredHandles::Opened::Discovered); }
    void onNotify(GoProDriver::Handle from, const uint8_t *data, size_t len);

    bool secure();
    bool discover(StoredHandles::Opened how);
    bool openStored();
    void learn(NimBLERemoteCharacteristic *cmdRsp, NimBLERemoteCharacteristic *qryRsp);
    static int onGap(struct ble_gap_event *ev, void *arg);

    NimBLERemoteCharacteristic *req_[GoProDriver::kRequests];
    CameraDetails details_;
    uint8_t checked_;
    CameraCell<bool> raw_;
    struct ble_gap_event_listener listener_;
    bool listening_;
};

#endif
