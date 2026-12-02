#pragma once

// GoPro link on the camera task: writes with response, a stored-handle fast
// path, and notifications queued raw for GoProDriver.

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

    // secure() runs first on every link. openStored() uses handles from an
    // earlier discovery; false means they are stale and discover() follows.
    bool secure();
    bool discover(StoredHandles::Opened how);
    bool openStored();
    void learn(NimBLERemoteCharacteristic *cmdRsp, NimBLERemoteCharacteristic *qryRsp);
    static int onGap(struct ble_gap_event *ev, void *arg);

    NimBLERemoteCharacteristic *req_[GoProDriver::kRequests]; // GP-0072, GP-0074, GP-0076
    CameraDetails details_;                                   // as dialled; known() only when stored
    uint8_t checked_;                                         // per slot: version checked this power-up
    // Driven by details_' handles with no client table. Worker writer, host
    // reader.
    CameraCell<bool> raw_;
    struct ble_gap_event_listener listener_;
    bool listening_;
};

#endif // CB_CAMERA
