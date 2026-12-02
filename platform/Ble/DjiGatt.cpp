#include "DjiGatt.h"

#if defined(CB_CAMERA)

#include "DjiAdvert.h"

bool DjiGatt::open(NimBLEClient *client, CameraLinkDiag &diag, const NimBLERemoteCharacteristic::notify_callback &onNotify)
{
    // Cleared BEFORE the lookup: they are assigned only when the service is
    // found, so an empty discovery would leave the last link's pointers in
    // place and write to characteristics of a link that is gone.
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
    if (!notify_->subscribe(true, onNotify, /*response=*/true))
    {
        diag.noSubscribe++;
        return false;
    }
    return true;
}

bool DjiGatt::write(const uint8_t *frame, uint8_t n)
{
    return write_ != nullptr && write_->writeValue(frame, n, /*response=*/false);
}

#endif // CB_CAMERA
