#include "GoProTransport.h"

#if defined(CB_CAMERA)

#include "BleGatt.h"

namespace
{
const uint16_t kFirmwareRevisionUuid16 = 0x2A26;
const uint16_t kCccdUuid16 = 0x2902;

bool bonded(NimBLEClient *client)
{
    const NimBLEConnInfo info = client->getConnInfo();
    return info.isEncrypted() && info.isBonded();
}
} // namespace

GoProTransport::GoProTransport(BleCentral &central, GoProDriver &driver)
    : BleTransport(central, driver), gopro_(driver), req_(), details_(), checked_(0), raw_(), listener_(),
      listening_(false)
{
}

void GoProTransport::begin()
{
    BleTransport::begin();
    raw_.begin();
    bleGattBegin();
}

void GoProTransport::endTransport()
{
    for (uint8_t i = 0; i < GoProDriver::kRequests; i++)
        req_[i] = nullptr;
    raw_.publish(false);
}

bool GoProTransport::subscribe()
{
    if (!secure())
    {
        diag().noSecurity++;
        return false;
    }
    details_ = CameraDetails();
    (void)gopro_.offered().read(details_);
    const uint8_t bit = StoredHandles::slotBit(slot());
    if (!details_.known())
    {
        checked_ = (uint8_t)(checked_ & ~bit);
    }
    else if (bit != 0 && client_->getServices(false).empty())
    {
        if (openStored())
        {
            openedHow_ = (uint8_t)StoredHandles::Opened::Stored;
            return true;
        }
        if (!client_->isConnected())
        {
            diag().noSubscribe++;
            return false;
        }
        return discover(StoredHandles::Opened::Replaced);
    }
    return discover(StoredHandles::Opened::Discovered);
}

bool GoProTransport::secure()
{
    return bonded(client_) || (client_->secureConnection() && bonded(client_));
}

int GoProTransport::onGap(struct ble_gap_event *ev, void *arg)
{
    GoProTransport *self = (GoProTransport *)arg;
    if (ev->type != BLE_GAP_EVENT_NOTIFY_RX || !self->raw_.latest(false) || self->client_ == nullptr ||
        ev->notify_rx.conn_handle != self->client_->getConnHandle())
    {
        return 0;
    }
    const uint16_t h = ev->notify_rx.attr_handle;
    const bool command = h == self->details_.handle[GoProDriver::CommandRsp];
    if (!command && h != self->details_.handle[GoProDriver::QueryRsp])
    {
        return 0;
    }
    uint8_t d[GoProDriver::Notifications::kBytes];
    const uint16_t n = OS_MBUF_PKTLEN(ev->notify_rx.om);
    if (n == 0 || n > sizeof d)
    {
        return 0;
    }
    os_mbuf_copydata(ev->notify_rx.om, 0, n, d);
    self->onNotify(command ? GoProDriver::CommandRsp : GoProDriver::QueryRsp, d, n);
    return 0;
}

bool GoProTransport::openStored()
{
    if (!listening_)
    {
        listening_ = ble_gap_event_listener_register(&listener_, &GoProTransport::onGap, this) == 0;
    }
    if (!listening_)
    {
        return false;
    }
    const uint16_t conn = client_->getConnHandle();
    const uint8_t bit = StoredHandles::slotBit(slot());
    if ((checked_ & bit) == 0)
    {
        char ver[CameraDetails::kVersionChars];
        const uint8_t n = bleGattReadByUuid16(conn, kFirmwareRevisionUuid16, (uint8_t *)ver, sizeof ver);
        if (!details_.sameVersion(ver, n))
        {
            return false;
        }
        checked_ = (uint8_t)(checked_ | bit);
    }
    raw_.publish(true);
    const uint8_t on[2] = {1, 0};
    for (uint8_t cccd : {GoProDriver::CommandCccd, GoProDriver::QueryCccd})
    {
        if (!bleGattWrite(conn, details_.handle[cccd], on, sizeof on))
        {
            raw_.publish(false);
            return false;
        }
    }
    return true;
}

void GoProTransport::learn(NimBLERemoteCharacteristic *cmdRsp, NimBLERemoteCharacteristic *qryRsp)
{
    NimBLERemoteDescriptor *cd = cmdRsp->getDescriptor(NimBLEUUID(kCccdUuid16));
    NimBLERemoteDescriptor *qd = qryRsp->getDescriptor(NimBLEUUID(kCccdUuid16));
    if (cd == nullptr || qd == nullptr)
    {
        return;
    }
    GoProDriver::Learned l;
    l.slot = slot();
    CameraDetails &d = l.details;
    d.of = bond();
    for (uint8_t i = 0; i < GoProDriver::kRequests; i++)
        d.handle[i] = req_[i]->getHandle();
    d.handle[GoProDriver::CommandRsp] = cmdRsp->getHandle();
    d.handle[GoProDriver::QueryRsp] = qryRsp->getHandle();
    d.handle[GoProDriver::CommandCccd] = cd->getHandle();
    d.handle[GoProDriver::QueryCccd] = qd->getHandle();
    d.verLen = bleGattReadByUuid16(client_->getConnHandle(), kFirmwareRevisionUuid16, (uint8_t *)d.ver, sizeof d.ver);
    if (!d.known())
    {
        return;
    }
    checked_ = (uint8_t)(checked_ | StoredHandles::slotBit(slot()));
    (void)gopro_.learned().send(l);
}

bool GoProTransport::discover(StoredHandles::Opened how)
{
    raw_.publish(false);
    openedHow_ = (uint8_t)how;
    NimBLERemoteService *svc = client_->getService(NimBLEUUID(kGoProServiceUuid16));
    NimBLERemoteCharacteristic *cmdRsp = nullptr, *qryRsp = nullptr;
    if (svc != nullptr)
    {
        req_[GoProDriver::Command] = svc->getCharacteristic(NimBLEUUID(kGoProCommandReqUuid));
        req_[GoProDriver::Settings] = svc->getCharacteristic(NimBLEUUID(kGoProSettingsReqUuid));
        req_[GoProDriver::Query] = svc->getCharacteristic(NimBLEUUID(kGoProQueryReqUuid));
        cmdRsp = svc->getCharacteristic(NimBLEUUID(kGoProCommandRspUuid));
        qryRsp = svc->getCharacteristic(NimBLEUUID(kGoProQueryRspUuid));
    }
    if (!req_[GoProDriver::Command] || !req_[GoProDriver::Settings] || !req_[GoProDriver::Query] || !cmdRsp ||
        !qryRsp)
    {
        diag().noService++;
        return false;
    }
    const bool subscribed =
        cmdRsp->subscribe(true, [this](NimBLERemoteCharacteristic *, uint8_t *d, size_t n, bool) { onNotify(GoProDriver::CommandRsp, d, n); }, true) && qryRsp->subscribe(true, [this](NimBLERemoteCharacteristic *, uint8_t *d, size_t n, bool) { onNotify(GoProDriver::QueryRsp, d, n); }, true);
    if (!subscribed)
    {
        diag().noSubscribe++;
        return false;
    }
    if (StoredHandles::slotBit(slot()) != 0)
    {
        learn(cmdRsp, qryRsp);
    }
    return true;
}

bool GoProTransport::writeFrame(uint8_t channel, const uint8_t *frame, uint8_t n)
{
    const bool raw = raw_.latest(false);
    if (channel >= GoProDriver::kRequests || (!raw && req_[channel] == nullptr))
    {
        return false;
    }
    return raw ? bleGattWrite(client_->getConnHandle(), details_.handle[channel], frame, n)
               : req_[channel]->writeValue(frame, n, true);
}

void GoProTransport::onNotify(GoProDriver::Handle from, const uint8_t *data, size_t len)
{
    diag().notifications++;
    (void)gopro_.notifications().push(from, data, len);
}

#endif
