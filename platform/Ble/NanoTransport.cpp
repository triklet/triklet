#include "NanoTransport.h"

#if defined(CB_CAMERA)

NanoTransport::NanoTransport(BleCentral &central, NanoDriver &driver)
    : BleTransport(central, driver), nano_(driver)
{
}

bool NanoTransport::subscribe()
{
    if (!gatt_.open(client_, diag(), [this](NimBLERemoteCharacteristic *, uint8_t *d, size_t n, bool) { onNotify(d, n); }))
    {
        return false;
    }

    const uint8_t kNotifyPrime[2] = {0x01, 0x00};
    (void)gatt_.notifyCharacteristic()->writeValue(kNotifyPrime, sizeof kNotifyPrime, false);
    return true;
}

void NanoTransport::endTransport()
{
    gatt_.close();
}

bool NanoTransport::writeFrame(uint8_t, const uint8_t *frame, uint8_t n)
{
    return gatt_.write(frame, n);
}

void NanoTransport::onNotify(const uint8_t *data, size_t len)
{
    uint16_t off = 0;
    while (off < (uint16_t)len)
    {
        DumlFrame f;
        const DumlParseResult r = dumlParse(data + off, (uint16_t)len - off, f);
        if (r != DumlParseResult::ValidFrame)
        {
            break;
        }
        if (NanoDriver::wanted(f))
        {
            diag().notifications++;
            (void)nano_.notifications().push(0, data + off, f.frameLen);
        }
        off = (uint16_t)(off + f.frameLen);
    }
}

#endif
