#include "GoProTransport.h"

#if defined(CB_CAMERA)

#include "BleGatt.h"

namespace
{
// Device Information's Firmware Revision String, and the descriptor a
// subscribe writes.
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

// Camera task, as the link goes.
void GoProTransport::endTransport()
{
    for (uint8_t i = 0; i < GoProDriver::kRequests; i++)
        req_[i] = nullptr;
    raw_.publish(false);
}

// The characteristics and the two subscriptions, by this camera's stored
// handles where it has them and by discovery where not. Encrypted first on
// every path, as the camera expects (Open GoPro BLE setup: pair, then
// discover); on a first link that is the pairing and the bond write.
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
        // Nothing kept for this camera: a version the slot's last camera had
        // checked is not this one's.
        checked_ = (uint8_t)(checked_ & ~bit);
    }
    // Only where the client holds no table: a reconnect within a power-up has
    // the one its first connect discovered (BleClients.h). A bind has no slot
    // yet and discovers, paired by secure() first.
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

// Encryption by the bond, or on a first link the pairing that makes one. A
// link that comes out unencrypted or unbonded carries nothing: every vendor
// characteristic needs the encryption, and an unbonded one would pair again at
// the next connect. A link the bond already encrypted (the camera may ask
// first) is not started again: that would only refresh the key.
bool GoProTransport::secure()
{
    return bonded(client_) || (client_->secureConnection() && bonded(client_));
}

// Host task. On a link driven by stored handles the client's table is empty
// and routes nothing, so the two notifying handles are picked out here.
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
    // Handles hold for as long as the camera's firmware does, and the camera
    // may have been updated while the bridge was off: the version is compared
    // at the first connect of a power-up, before any handle is used.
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
    raw_.publish(true); // before the subscribes, so nothing they start is missed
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

// Inside the window the connect blocks in, after the subscribes: one more
// request on the slow path, so the fast one has a version to check against.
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
        return; // nothing to check them against, so nothing kept
    }
    checked_ = (uint8_t)(checked_ | StoredHandles::slotBit(slot())); // read on this power-up already
    (void)gopro_.learned().send(l);
}

bool GoProTransport::discover(StoredHandles::Opened how)
{
    // A link driven by stored handles is the client's from here: its table
    // routes what the listener did.
    raw_.publish(false);
    openedHow_ = (uint8_t)how; // said on the failure too: the loop marks a Replaced slot without an Up
    // Resolve and subscribe once, here, inside the window connect already
    // blocks in: the first lookup is a GATT discovery, and the GoPro caches no
    // subscriptions, so this is per connection.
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
    // With response: NimBLE's default writes the CCCD as a Write Command, which
    // reports success as it leaves the radio and which the camera drops (both
    // "accepted" subscriptions delivered nothing). A Write Request is answered,
    // so a refusal shows here.
    const bool subscribed =
        cmdRsp->subscribe(true, [this](NimBLERemoteCharacteristic *, uint8_t *d, size_t n, bool) { onNotify(GoProDriver::CommandRsp, d, n); }, /*response=*/true) && qryRsp->subscribe(true, [this](NimBLERemoteCharacteristic *, uint8_t *d, size_t n, bool) { onNotify(GoProDriver::QueryRsp, d, n); }, /*response=*/true);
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
    // With response, always. The vendor request characteristics are [write]
    // only: the camera drops a Write Command with no error (three minutes of
    // no-response readiness polls went unanswered on an open link).
    const bool raw = raw_.latest(false);
    if (channel >= GoProDriver::kRequests || (!raw && req_[channel] == nullptr))
    {
        return false;
    }
    return raw ? bleGattWrite(client_->getConnHandle(), details_.handle[channel], frame, n)
               : req_[channel]->writeValue(frame, n, /*response=*/true);
}

// Host task: queue the raw packet and nothing else. A full queue drops the
// packet, which the reassembler then rejects as a counter gap -- a lost frame,
// never a torn one.
void GoProTransport::onNotify(GoProDriver::Handle from, const uint8_t *data, size_t len)
{
    diag().notifications++;
    (void)gopro_.notifications().push(from, data, len);
}

#endif // CB_CAMERA
