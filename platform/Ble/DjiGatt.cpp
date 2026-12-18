#include "DjiGatt.h"

#if defined(CB_CAMERA)

#include "DjiAdvert.h"

bool DjiGatt::open(NimBLEClient *client, CameraLinkDiag &diag, const NimBLERemoteCharacteristic::notify_callback &onNotify)
{
    close();
    NimBLERemoteService *svc = client->getService(NimBLEUUID(kDjiServiceUuid16));
    if (svc != nullptr)
    {
        write_ = svc->getCharacteristic(NimBLEUUID(kDjiWriteUuid16));
        notify_ = svc->getCharacteristic(NimBLEUUID(kDjiNotifyUuid16));
    }
    if (write_ == nullptr || notify_ == nullptr)
    {
        diag.noService++;
        return false;
    }
    if (!notify_->subscribe(true, onNotify, true))
    {
        diag.noSubscribe++;
        return false;
    }
    return true;
}

bool DjiGatt::write(const uint8_t *frame, uint8_t n)
{
    return write_ != nullptr && write_->writeValue(frame, n, false);
}

#endif
