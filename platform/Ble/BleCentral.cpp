#include "BleCentral.h"

#if defined(CB_CAMERA)

#include <Arduino.h> // millis(): NimBLE 2.x does not bring it in
#include "BleAddr.h"
#include "BleBinding.h"
#include "BleBonds.h"
#include "BleDial.h"
#include "BleRadio.h"
#include "CameraSlots.h"
#include "RtosTask.h"

#include "esp_bt.h"
#include "esp_timer.h"

// The stack's own store, which NimBLEDevice::init() installs.
#include "nimble/nimble/host/store/config/include/store/config/ble_store_config.h"

#if CB_BLE_SLEEP_AT_INIT
// Modem sleep on the ESP32-C3's controller, which takes it at start-up (the
// ESP32's has it compiled in by the core). NimBLE builds the controller
// configuration inside NimBLEDevice::init() and offers no way in, so the one
// call it makes to start the controller is wrapped at link time (the target
// pre-script adds the flag for exactly the images that compile this) and the
// two fields are set on the way through. The radio is then off 72 % of the time
// on a 15 ms link and 91 % on a 50 ms one, with no change in a GATT round trip
// or a camera switch, and nothing gained while a scan runs or the Setup access
// point is up. The sleep clock is the main crystal: no target is known to carry
// a 32 kHz one.
extern "C" esp_err_t __real_esp_bt_controller_init(esp_bt_controller_config_t *cfg);
extern "C" esp_err_t __wrap_esp_bt_controller_init(esp_bt_controller_config_t *cfg)
{
    cfg->sleep_mode = ESP_BT_SLEEP_MODE_1;
    cfg->sleep_clock = ESP_BT_SLEEP_CLOCK_MAIN_XTAL;
    return __real_esp_bt_controller_init(cfg);
}
#endif

namespace
{
// The Arduino loop task's own priority. Above it the worker could preempt the
// FC poll it exists to protect; below it RUN's loop, which never sleeps, would
// starve the worker. Equal shares the slice and blocks on the radio anyway.
const uint32_t kWorkerPriority = 1;
// Fine enough for the GoPro's 500 ms readiness retry, 1 s status poll and 3 s
// keep-alive, and coarse enough that an idle link costs almost nothing.
const uint32_t kEngineTickMs = 10;
// How long a connect waits for the link it is replacing to be down, in
// kEngineTickMs ticks. 15 ms measured; generous because being wrong is a
// refused bind and waiting costs a worker that was going to block anyway.
const uint8_t kReleaseTicks = 50;
// Core 0, leaving core 1 to the Arduino loop task and the FC wire. On a unicore
// part there is one core and this names it.
const int kWorkerCore = 0;

// BleCentral::refuseStoreWrites(); read on the host task.
RtosWord<bool> gRefuseStoreWrites(false);

// The bond store keeps one bond per slot of the paired set, and
// platformio.ini is where the stack is told so.
static_assert(CONFIG_BT_NIMBLE_MAX_BONDS == kCameraSlots, "the bond store holds one bond per slot");
// A client per camera (BleClients.h) within the stack's connection ceiling;
// createClient only warns past it.
static_assert(kCameraClients <= CONFIG_BT_NIMBLE_MAX_CONNECTIONS, "a client per camera fits the stack");

// BleDial.h spells the stack's error by value so the native suite can read it.
// The macro tests its argument, and the unary plus hands it an int: gcc 8
// warns on the enum constant itself, and gcc 10 and later on a cast of it.
static_assert(kDialNotEstablished == BLE_HS_HCI_ERR(+BLE_ERR_CONN_ESTABLISHMENT),
              "the redial rule names the stack's own error");
static_assert(kSupervisionTimeoutMs == BLE_GAP_INITIAL_SUPERVISION_TIMEOUT * 10,
              "the boot hold counts from the supervision timeout the clients ask for");

// The bond store's status handler, in place of the stack's own. That one tries
// to make room by unpairing the oldest peer, and with more than one peer held
// it lists them into a buffer of one and fails: the pairing completes, the new
// bond is not kept, and nothing is said (seen on the ESP32-C3). A bond that
// does not fit is a ninth, and it is refused: the host asks before a pairing
// starts (BLE_STORE_EVENT_FULL) and when a write does not fit
// (BLE_STORE_EVENT_OVERFLOW); both are answered the same and nothing held is
// removed.
int refuseBondOverflow(struct ble_store_status_event *, void *)
{
    return BLE_HS_ESTORE_CAP;
}

// The bond store's write, in place of the stack's own for a key. When a camera
// has lost its half of a bond the host pairs afresh by itself (ble_sm.c, the
// PIN-or-key-missing branch), deleting nothing, so the new key replaces the
// held one in the table. The stack's NVS layer writes to flash only when the
// table grows, so the old key stays in flash, where the next boot finds it and
// the camera refuses the link. A held key is deleted first, so the write that
// follows is a new entry and reaches flash.
int writeBondThrough(int objType, const union ble_store_value *val)
{
    if (gRefuseStoreWrites.get())
    {
        return BLE_HS_ESTORE_FAIL;
    }
    if (objType == BLE_STORE_OBJ_TYPE_PEER_SEC || objType == BLE_STORE_OBJ_TYPE_OUR_SEC)
    {
        union ble_store_key key{};
        ble_store_key_from_value_sec(&key.sec, &val->sec);
        ble_store_config_delete(objType, &key); // BLE_HS_ENOENT when none is held
    }
    return ble_store_config_write(objType, val);
}

// The bond store's delete, in place of the stack's own, under the same gate as
// the write: while closed no bond is removed, by an explicit unpair or by the
// stack on its own (a camera that reports its key missing, say).
int deleteBondThrough(int objType, const union ble_store_key *key)
{
    if (gRefuseStoreWrites.get())
    {
        return BLE_HS_ESTORE_FAIL;
    }
    return ble_store_config_delete(objType, key);
}

// One level for everything the radio sends. The controller keeps a
// power per type, and the default type only fills in types nothing has set
// (esp_bt.h): on the ESP32, with the default at -12 dBm, the wake broadcast
// went out at +9 (read back on the SuperD). Each type is set, so
// no part's defaults decide. NimBLE's setPower(dBm, NimBLETxPowerType::All)
// makes the same three calls but derives the ordinal from dBm itself; the
// caller passes the ordinal, so it is set by level.
void setAllPowerTypes(int level)
{
    const esp_power_level_t l = static_cast<esp_power_level_t>(level);
    NimBLEDevice::setPowerLevel(l, ESP_BLE_PWR_TYPE_DEFAULT);
    NimBLEDevice::setPowerLevel(l, ESP_BLE_PWR_TYPE_ADV);
    NimBLEDevice::setPowerLevel(l, ESP_BLE_PWR_TYPE_SCAN);
}
} // namespace

void BleCentral::refuseStoreWrites(bool refuse)
{
    gRefuseStoreWrites.set(refuse);
}

const uint32_t BleCentral::kWorkerStackBytes;
const char *const BleCentral::kWorkerTaskName = "cb_camera";

BleCentral::BleCentral()
    : scan_(nullptr), clients_(), tables_(), linkOwner_(nullptr), started_(false), sessions_(),
      sessionCount_(0), published_(), setupLevel_(0), setupPower_(false), applied_(BlePolicy::Run), appliedRuns_(false), appliedWatched_(),
      quiet_(), quietSaid_(false), parkWanted_(false), parked_(false), linkHandle_(BLE_HS_CONN_HANDLE_NONE)
{
}

uint8_t BleCentral::attach(BleSession &session)
{
    if (started_ || sessionCount_ >= kSessions)
    {
        return kNoSession;
    }
    sessions_[sessionCount_] = &session;
    return sessionCount_++;
}

void BleCentral::begin(int runLevel, int setupLevel)
{
    setupLevel_ = setupLevel;
    // A host that did not start leaves started_ false: no worker, so nothing
    // scans or dials, and the caller reports it.
    if (!NimBLEDevice::init(""))
    {
        return;
    }
    ble_hs_cfg.store_status_cb = &refuseBondOverflow;
    ble_hs_cfg.store_write_cb = &writeBondThrough;
    ble_hs_cfg.store_delete_cb = &deleteBondThrough;
    // Power is configured here, never inherited. The framework defaults
    // are +3 dBm on the ESP32 and +9 on the C3.
    setAllPowerTypes(runLevel);
    // Just Works bonding: the GoPro pairs once per client and NimBLE persists
    // the bond in NVS. This configures what the stack offers and
    // initiates nothing; only the GoPro's transport asks for security. The
    // Nano, which has never asked, sees no negotiation.
    NimBLEDevice::setSecurityAuth(/*bonding=*/true, /*mitm=*/false, /*sc=*/true);
    // The bridge hands a peer its link key and no identity resolving key.
    // The stack's default hands over both, and its identity key is one constant
    // on every board; a peer holding a pairing with that key refused a new
    // address. The address never rotates, so nothing needs one.
    NimBLEDevice::setSecurityInitKey(BLE_SM_PAIR_KEY_DIST_ENC);
    // The host answers from here on, so bond questions may reach it.
    bleBonds().hostStarted();

    scan_ = NimBLEDevice::getScan();
    scan_->setScanCallbacks(this, /*wantDuplicates=*/true);
    scan_->setActiveScan(false); // Listen only, transmit nothing
    // The scan receiver duty (BleRadio.h); the window is set by applyPolicy.
    scan_->setInterval(kScanIntervalMs);
    scan_->setMaxResults(0); // callback only; retain no results
    // Not started here: the worker starts it once the loop task's first pass
    // has published a scan that runs (publishScan; none runs while the camera
    // function is off).

    // Once, here, and never destroyed. Everything that can block on the radio
    // runs there from now on; the loop task only posts and drains.
    if (!started_)
    {
        // Before anything that writes them. A reader before the first write takes its own stand-in.
        scanWanted_.begin();
        dialling_.begin();
        activeScan_.begin();
        quiet_.begin();
        adverts_.begin();
        commands_.begin();
        for (uint8_t i = 0; i < sessionCount_; i++)
        {
            sessions_[i]->begin();
        }
        started_ = rtosStartTask(&BleCentral::workerEntry, kWorkerTaskName, kWorkerStackBytes, this,
                                 kWorkerPriority, kWorkerCore);
    }
}

void BleCentral::localAddress(uint8_t out[6]) const
{
    // NimBLE's native order is the bond's: no reversal (bondOf's rule).
    memcpy(out, NimBLEDevice::getAddress().getVal(), 6);
}

void BleCentral::workerEntry(void *self)
{
    static_cast<BleCentral *>(self)->workerLoop();
}

void BleCentral::workerLoop()
{
    for (;;)
    {
        if (stopping())
        {
            rtosPark(parked_);
        }
        // Each session reads millis() at execution: a step before it may have
        // blocked for a connect timeout.
        applyPolicy();
        noteQuiet();
        cameraTaskTurn(commands_, sessions_, sessionCount_, pdMS_TO_TICKS(kEngineTickMs));
        noteQuiet();
    }
}

// After each act of the worker's, so the word is never older than the act.
void BleCentral::noteQuiet()
{
    sayQuiet(!appliedRuns_ && !scanning() && linked() == nullptr && !ble_gap_adv_active());
}

void BleCentral::sayQuiet(bool quiet)
{
    if (quiet != quietSaid_)
    {
        quietSaid_ = quiet;
        quiet_.publish(quiet);
    }
}

NimBLEClient *BleCentral::linked() const
{
    for (uint8_t i = 0; i < kCameraClients; i++)
    {
        if (clients_[i] != nullptr && clients_[i]->isConnected())
        {
            return clients_[i];
        }
    }
    return nullptr;
}

bool BleCentral::connect(const BleBond &b, NimBLEClient *&client, BleSession &by)
{
    if (stopping())
    {
        return false;
    }
    // On the air from here, before anything below can block; the turn's end
    // says when it is over.
    sayQuiet(false);
    // One link at a time: take it back and WAIT, because NimBLE's disconnect
    // returns long before the link is down and a connect over a live link is
    // refused in a millisecond.
    linkOwner_ = nullptr;
    if (NimBLEClient *up = linked())
    {
        up->disconnect();
        for (uint8_t i = 0; i < kReleaseTicks && up->isConnected(); i++)
        {
            vTaskDelay(pdMS_TO_TICKS(kEngineTickMs));
        }
        // Still up: a dial through another client would be a second link.
        if (up->isConnected())
        {
            client = up;
            resumeScan();
            return false;
        }
    }
    // This camera's own client when one holds its table (BleClients.h).
    const uint8_t slot = tables_.pick(b);
    if (clients_[slot] == nullptr)
    {
        clients_[slot] = NimBLEDevice::createClient();
    }
    NimBLEClient *c = clients_[slot];
    client = c;
    c->setConnectTimeout(kConnectTimeoutS * 1000u); // NimBLE 2.x takes milliseconds
    // Before the scan stops, so the detection window keeps listening, and
    // outside the connect's own bound.
    while (bootDialWaitMs((uint64_t)esp_timer_get_time() / 1000) > 0)
    {
        if (by.dialOvertaken() || stopping())
        {
            return false;
        }
        vTaskDelay(pdMS_TO_TICKS(kEngineTickMs));
    }
    if (scan_ != nullptr)
    {
        scan_->stop();
    }
    // addrOf, never NimBLEAddress's uint8_t[6] constructor (BleAddr.h): it
    // reverse-copies and would dial the mirror-image address, timing out
    // (BLE_HS_ETIMEOUT) while the scan hears the camera.
    const uint32_t dialStart = millis();
    uint8_t dials = 0;
    // Published before the first test of dialOvertaken(), so a disconnect()
    // that lands after the test finds a dial to cancel (abandonOvertakenDial).
    dialling_.publish(&by);
    // Drop the client's attribute table unless it is this camera's: the stack
    // routes a notification by handle through it (after a Nano link, a GoPro
    // subscribed and never answered). Tracked here and not read back from the
    // client, which takes the new address before it dials and drops the table
    // only when the dial succeeds.
    const bool fresh = !tables_.holds(slot, b);
    for (;;)
    {
        // Overtaken before or between dials, or stopping: nobody wants this
        // link.
        if (by.dialOvertaken() || stopping())
        {
            break;
        }
        if (c->connect(addrOf(b), /*deleteAttributes=*/fresh))
        {
            dialling_.publish(nullptr);
            tables_.connected(slot, b);
            linkOwner_ = &by;
            linkHandle_.set(c->getConnHandle());
            return true;
        }
        // An unanswered dial is dialled again inside this connect's own bound
        // (BleDial.h); anything else is the answer.
        dials++;
        const uint8_t leftS =
            redialTimeoutS(c->getLastError(), dials, millis() - dialStart, kConnectTimeoutS);
        if (leftS == 0)
        {
            break;
        }
        c->setConnectTimeout(leftS * 1000u);
    }
    dialling_.publish(nullptr);
    resumeScan();
    return false;
}

void BleCentral::abandonOvertakenDial()
{
    BleSession *by = dialling_.latest(nullptr);
    if (by != nullptr && by->dialOvertaken())
    {
        // The host's own cancel, safe from any task. The interrupted connect
        // completes failed; with no dial pending it answers so, harmlessly.
        (void)ble_gap_conn_cancel();
    }
}

void BleCentral::release(BleSession &by)
{
    // Only the session whose link this is may end it; the declaration says why.
    if (linkOwner_ == &by)
    {
        if (NimBLEClient *up = linked())
        {
            up->disconnect();
        }
        linkOwner_ = nullptr;
        linkHandle_.set(BLE_HS_CONN_HANDLE_NONE);
    }
    resumeScan();
}

bool BleCentral::stop(uint32_t boundMs)
{
    if (!started_)
    {
        return true;
    }
    parkWanted_.set(true);
    // The host's own calls, safe from any task. A pending GATT request fails
    // when its link goes down, which frees a worker waiting on one. A handle
    // the camera has already closed answers BLE_HS_ENOTCONN, harmlessly.
    (void)ble_gap_conn_cancel();
    const uint16_t h = linkHandle_.get();
    if (h != BLE_HS_CONN_HANDLE_NONE)
    {
        (void)ble_gap_terminate(h, BLE_ERR_REM_USER_CONN_TERM);
    }
    const uint32_t start = millis();
    while (!parked_.get() && millis() - start < boundMs)
    {
        vTaskDelay(1);
    }
    if (!parked_.get())
    {
        return false;
    }
    NimBLEDevice::deinit(/*clearAll=*/true);
    return true;
}

void BleCentral::resumeScan()
{
    // The listener the detected set reads runs whether or not a camera is
    // linked, as long as the policy says it runs (appliedRuns_); otherwise the
    // first attempt at boot silences the scan for the rest of the run.
    if (scan_ != nullptr && appliedRuns_ && !scan_->isScanning())
    {
        scan_->start(0); // 0 ms: until stopped
    }
}

bool BleCentral::broadcast(const uint8_t *data, uint8_t n)
{
    if (!policyScans(applied_) || ble_gap_adv_active() || ble_gap_adv_set_data(data, n) != 0)
    {
        return false;
    }
    struct ble_gap_adv_params p{};
    p.conn_mode = BLE_GAP_CONN_MODE_UND;
    p.disc_mode = BLE_GAP_DISC_MODE_GEN;
    p.itvl_min = 0x20; // 0.625 ms units: 20 ms
    p.itvl_max = 0x40;
    return ble_gap_adv_start(BLE_OWN_ADDR_PUBLIC, nullptr, kWakeBroadcastMs, &p, &BleCentral::onBroadcastGap, nullptr) == 0;
}

// Host task. The connectable PDU is the form the camera woke to, so
// something may connect; with no peripheral role nothing could serve it.
int BleCentral::onBroadcastGap(struct ble_gap_event *ev, void *)
{
    if (ev->type == BLE_GAP_EVENT_CONNECT && ev->connect.status == 0)
    {
        (void)ble_gap_terminate(ev->connect.conn_handle, BLE_ERR_REM_USER_CONN_TERM);
    }
    return 0;
}

// Published only when it changes. Before begin() nothing is published, and the
// first pass after it publishes the lot.
void BleCentral::publishScan(const BleScan &want)
{
    if (!started_ || want == published_)
    {
        return;
    }
    scanWanted_.publish(want);
    published_ = want;
}

void BleCentral::applyPolicy()
{
    BleScan want;
    (void)scanWanted_.read(want);
    if (!setupPower_ && want.setup)
    {
        // SETUP's level, for every scan and dial from here on; RUN's
        // comes back with the restart that leaves SETUP.
        setAllPowerTypes(setupLevel_);
        setupPower_ = true;
    }
    // A whitelisting policy also restarts when the set changes under it (a
    // camera removed in SETUP during the status scan), so the controller never
    // addresses a camera the set no longer holds.
    const bool listChanged = policyWhitelists(want.policy) && !(want.watched == appliedWatched_);
    if ((want.policy == applied_ && want.runs == appliedRuns_ && !listChanged) || scan_ == nullptr)
    {
        return;
    }
    // Stopped before it is retyped: NimBLE takes the scan type at start.
    // Published before the restart, so the scan callback never feeds discovery
    // from a passive scan nor a passive consumer from an active one.
    scan_->stop();
    applied_ = want.policy;
    appliedRuns_ = want.runs;
    activeScan_.publish(policyActive(want.policy));
    if (want.runs)
    {
        // The scan transmits nothing where availability is the only consumer;
        // discovery's active scan is the user-initiated exception (a Pair
        // action in SETUP), and RUN_LISTEN is the bounded, addressed one.
        //
        // Order matters: the filter policy is taken at start, so the whitelist
        // must already hold the set; loading it while a scan runs would filter
        // against a list that is not the set's.
        applyWhitelist(want);
        appliedWatched_ = want.watched;
        scan_->setActiveScan(policyActive(want.policy));
        // The window is taken at start like the type, so a duty can neither
        // outlive its policy nor fail to begin with it.
        scan_->setWindow(policyWindowMs(want.policy));
        resumeScan();
    }
}

void BleCentral::applyWhitelist(const BleScan &want)
{
    if (!policyWhitelists(want.policy))
    {
        // Every other policy filters the STREAM, so the controller must
        // not filter as well -- with a stale whitelist still loaded it would
        // drop advertisements availability is required to hear.
        scan_->setFilterPolicy(BLE_HCI_SCAN_FILT_NO_WL);
        return;
    }
    // The whitelist IS the detection filter: the addresses the loop's scan
    // record carries, not a second copy. Written from the worker alone, never
    // against a half-built set. NimBLE's whitelist is global with no clear, so
    // it is emptied by removing what is in it, and rebuilt whole on every entry
    // to the policy and on a change of the set under it (at most kCameraSlots
    // addresses, rarely) rather than patched entry by entry.
    while (NimBLEDevice::getWhiteListCount() > 0)
    {
        NimBLEDevice::whiteListRemove(NimBLEDevice::getWhiteListAddress(0));
    }
    BleBond b;
    for (uint8_t i = 0; want.watched.at(i, b); i++)
    {
        // addrOf, never NimBLEAddress's uint8_t[6] constructor (BleAddr.h): a
        // mirrored address would filter out exactly the cameras the list
        // admits, and the listening period would hear nothing and look correct.
        NimBLEDevice::whiteListAdd(addrOf(b));
    }
    scan_->setFilterPolicy(BLE_HCI_SCAN_FILT_USE_WL);
}

bool BleCentral::scanning() const
{
    return scan_ != nullptr && scan_->isScanning();
}

void BleCentral::onResult(const NimBLEAdvertisedDevice *d)
{
    // Interesting here is the address, not the model: detection filters this
    // scan to the stored set's addresses. Classifying would never record a
    // paired camera whose advertisement carries nothing to classify (an Osmo
    // Nano sends a passive scan its local name and no manufacturer data), and
    // would record unpaired GoPros, letting strangers crowd the user's camera
    // out of a table sized for the set. Discovery for pairing is a second
    // consumer that does classify: while the scan is active every advertisement
    // goes to the loop, which parses it there.
    BleAdvert a;
    a.bond = bondOf(d->getAddress());
    BleScan want;
    if (!activeScan_.latest(false) && !(scanWanted_.read(want) && want.watched.holds(a.bond)))
    {
        return;
    }
    const std::vector<uint8_t> &payload = d->getPayload();
    a.ms = millis();
    a.rssi = (int8_t)d->getRSSI();
    a.len = (uint8_t)(payload.size() < kAdvertBytes ? payload.size() : kAdvertBytes);
    memcpy(a.payload, payload.data(), a.len);
    adverts_.sendNewest(a); // the newest says most about the camera
}

#endif // CB_CAMERA
