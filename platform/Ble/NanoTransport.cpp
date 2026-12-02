#include "NanoTransport.h"

#if defined(CB_CAMERA)

NanoTransport::NanoTransport(BleCentral &central, NanoDriver &driver)
    : BleTransport(central, driver), nano_(driver)
{
}

// The two characteristics, the subscription and its prime.
bool NanoTransport::subscribe()
{
    if (!gatt_.open(client_, diag(), [this](NimBLERemoteCharacteristic *, uint8_t *d, size_t n, bool) { onNotify(d, n); }))
    {
        return false;
    }

    // Two bytes to the fff4 VALUE. Every run that opened a stream did this; no
    // run has isolated it, so its necessity is unproven (run A did it and still
    // received nothing: not sufficient). Sent OUTSIDE write() so a probe is not
    // charged to the link counters as a command.
    const uint8_t kNotifyPrime[2] = {0x01, 0x00};
    (void)gatt_.notifyCharacteristic()->writeValue(kNotifyPrime, sizeof kNotifyPrime, /*response=*/false);
    return true;
}

void NanoTransport::endTransport()
{
    gatt_.close();
}

bool NanoTransport::writeFrame(uint8_t, const uint8_t *frame, uint8_t n)
{
    // Without response on this camera.
    return gatt_.write(frame, n);
}

// Host task. At MTU 517 a notification can carry more than one frame, so this
// walks the packet by each frame's declared length; on this camera the packets
// are full and a second frame would otherwise be lost silently.
void NanoTransport::onNotify(const uint8_t *data, size_t len)
{
    uint16_t off = 0;
    while (off < (uint16_t)len)
    {
        DumlFrame f;
        const DumlParseResult r = dumlParse(data + off, (uint16_t)len - off, f);
        // No frame boundary means nothing further is one. A failed CRC discards
        // the frame whole and stops the walk: a bad length would point
        // the next offset into the middle of something.
        if (r != DumlParseResult::ValidFrame)
        {
            break;
        }
        if (NanoDriver::wanted(f))
        {
            diag().notifications++;
            // A full queue drops it. A kept frame is one of four kinds that all
            // repeat, so the next one carries the value; nothing is a one-shot.
            (void)nano_.notifications().push(0, data + off, f.frameLen);
        }
        off = (uint16_t)(off + f.frameLen);
    }
}

#endif // CB_CAMERA
