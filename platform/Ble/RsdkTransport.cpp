#include "RsdkTransport.h"

#if defined(CB_CAMERA)

#include "DjiAdvert.h"

RsdkTransport::RsdkTransport(BleCentral &central, RsdkDriver &driver)
    : BleTransport(central, driver), rsdk_(driver)
{
}

bool RsdkTransport::subscribe()
{
    return gatt_.open(client_, diag(), [this](NimBLERemoteCharacteristic *, uint8_t *d, size_t n, bool) { onNotify(d, n); });
}

void RsdkTransport::endTransport()
{
    gatt_.close();
}

bool RsdkTransport::writeFrame(uint8_t, const uint8_t *frame, uint8_t n)
{
    return gatt_.write(frame, n);
}

// Host task. A packet may carry more than one frame, and a DUML frame among
// them is stepped over by its own length and never read.
void RsdkTransport::onNotify(const uint8_t *data, size_t len)
{
    uint16_t off = 0;
    while (off < (uint16_t)len)
    {
        const uint16_t left = (uint16_t)(len - off);
        uint16_t skip = 0;
        if (djiDumlFrameLength(data + off, left, skip))
        {
            off = (uint16_t)(off + skip);
            continue;
        }
        RsdkFrame f;
        if (rsdkParse(data + off, left, f) != RsdkParseResult::ValidFrame)
        {
            break;
        }
        if (RsdkDriver::wanted(f))
        {
            diag().notifications++;
            (void)rsdk_.notifications().push(0, data + off, f.frameLen);
        }
        off = (uint16_t)(off + f.frameLen);
    }
}

#endif // CB_CAMERA
