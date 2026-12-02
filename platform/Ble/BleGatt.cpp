#include "BleGatt.h"

#if defined(CB_CAMERA)

#include <NimBLEDevice.h>

#include "RtosQueue.h"

namespace
{

// One request at a time, the worker's. The host's callback answers it with
// the status through a queue of one, which the worker waits on.
struct Request
{
    RtosQueue<int, 1> done;
    uint8_t *buf;
    uint8_t cap;
    uint8_t len;
};
Request gReq = {};

void arm()
{
    int stale;
    (void)gReq.done.receive(stale, 0);
    gReq.len = 0;
}

// `rc` is what starting the request answered; one that started is waited out.
bool wait(int rc)
{
    if (rc != 0)
    {
        return false;
    }
    int status = -1;
    (void)gReq.done.receive(status, portMAX_DELAY);
    return status == 0;
}

int writeDone(uint16_t, const struct ble_gatt_error *err, struct ble_gatt_attr *, void *)
{
    (void)gReq.done.send(err->status);
    return 0;
}

int readDone(uint16_t, const struct ble_gatt_error *err, struct ble_gatt_attr *attr, void *)
{
    if (err->status == 0 && attr != nullptr)
    {
        uint16_t n = OS_MBUF_PKTLEN(attr->om);
        if (n > gReq.cap)
        {
            n = gReq.cap;
        }
        os_mbuf_copydata(attr->om, 0, n, gReq.buf);
        gReq.len = (uint8_t)n;
        (void)gReq.done.send(0);
        return 1; // the first one is the answer; ends the procedure
    }
    (void)gReq.done.send(err->status);
    return 0;
}

} // namespace

void bleGattBegin()
{
    gReq.done.begin();
}

bool bleGattWrite(uint16_t conn, uint16_t handle, const uint8_t *data, uint16_t len)
{
    arm();
    return wait(ble_gattc_write_flat(conn, handle, data, len, writeDone, nullptr));
}

uint8_t bleGattReadByUuid16(uint16_t conn, uint16_t uuid, uint8_t *out, uint8_t cap)
{
    arm();
    gReq.buf = out;
    gReq.cap = cap;
    ble_uuid16_t u;
    u.u.type = BLE_UUID_TYPE_16;
    u.value = uuid;
    (void)wait(ble_gattc_read_by_uuid(conn, 1, 0xFFFF, &u.u, readDone, nullptr));
    return gReq.len;
}

#endif // CB_CAMERA
