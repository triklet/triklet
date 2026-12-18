#include "BleCentral.h"

#if defined(CB_CAMERA)

#include <Arduino.h>
#include "BleAddr.h"
#include "BleBinding.h"
#include "BleBonds.h"
#include "BleDial.h"
#include "BleRadio.h"
#include "CameraSlots.h"
#include "RtosTask.h"

#include "esp_bt.h"
#include "esp_timer.h"

#include "nimble/nimble/host/store/config/include/store/config/ble_store_config.h"

#if CB_BLE_SLEEP_AT_INIT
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
const uint32_t kWorkerPriority = 1;
const uint32_t kEngineTickMs = 10;
const uint8_t kReleaseTicks = 50;
const int kWorkerCore = 0;

RtosWord<bool> gRefuseStoreWrites(false);

static_assert(CONFIG_BT_NIMBLE_MAX_BONDS == kCameraSlots, "the bond store holds one bond per slot");
static_assert(kCameraClients <= CONFIG_BT_NIMBLE_MAX_CONNECTIONS, "a client per camera fits the stack");

static_assert(kDialNotEstablished == BLE_HS_HCI_ERR(+BLE_ERR_CONN_ESTABLISHMENT),
              "the redial rule names the stack's own error");
static_assert(kSupervisionTimeoutMs == BLE_GAP_INITIAL_SUPERVISION_TIMEOUT * 10,
              "the boot hold counts from the supervision timeout the clients ask for");

int refuseBondOverflow(struct ble_store_status_event *, void *)
{
    return BLE_HS_ESTORE_CAP;
}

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
        ble_store_config_delete(objType, &key);
    }
    return ble_store_config_write(objType, val);
}

int deleteBondThrough(int objType, const union ble_store_key *key)
{
    if (gRefuseStoreWrites.get())
    {
        return BLE_HS_ESTORE_FAIL;
    }
    return ble_store_config_delete(objType, key);
}

void setAllPowerTypes(int level)
{
    const esp_power_level_t l = static_cast<esp_power_level_t>(level);
    NimBLEDevice::setPowerLevel(l, ESP_BLE_PWR_TYPE_DEFAULT);
    NimBLEDevice::setPowerLevel(l, ESP_BLE_PWR_TYPE_ADV);
    NimBLEDevice::setPowerLevel(l, ESP_BLE_PWR_TYPE_SCAN);
}

bool holdsLink(const NimBLEClient *c)
{
    return c->getConnHandle() != BLE_HS_CONN_HANDLE_NONE;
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
      quiet_(), quietSaid_(false), scanEnded_(false), parkWanted_(false), parked_(false), linkHandle_(BLE_HS_CONN_HANDLE_NONE)
{
}

uint8_t BleCentral::attach(BleSession &session)
{
    if (started() || sessionCount_ >= kSessions)
    {
        return kNoSession;
    }
    sessions_[sessionCount_] = &session;
    return sessionCount_++;
}

void BleCentral::begin(int runLevel, int setupLevel)
{
    setupLevel_ = setupLevel;
    if (!NimBLEDevice::init(""))
    {
        return;
    }
    ble_hs_cfg.store_status_cb = &refuseBondOverflow;
    ble_hs_cfg.store_write_cb = &writeBondThrough;
    ble_hs_cfg.store_delete_cb = &deleteBondThrough;
    setAllPowerTypes(runLevel);
    NimBLEDevice::setSecurityAuth(true, false, true);
    NimBLEDevice::setSecurityInitKey(BLE_SM_PAIR_KEY_DIST_ENC);
    bleBonds().hostStarted();

    scan_ = NimBLEDevice::getScan();
    scan_->setScanCallbacks(this, true);
    scan_->setActiveScan(false);
    scan_->setInterval(kScanIntervalMs);
    scan_->setMaxResults(0);

    if (!started())
    {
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
        started_.set(rtosStartTask(&BleCentral::workerEntry, kWorkerTaskName, kWorkerStackBytes, this,
                                   kWorkerPriority, kWorkerCore));
    }
}

void BleCentral::localAddress(uint8_t out[6]) const
{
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
        applyPolicy();
        if (scanEnded_.get())
        {
            scanEnded_.set(false);
            resumeScan();
        }
        noteQuiet();
        cameraTaskTurn(commands_, sessions_, sessionCount_, pdMS_TO_TICKS(kEngineTickMs));
        noteQuiet();
    }
}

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
        if (clients_[i] != nullptr && holdsLink(clients_[i]))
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
    sayQuiet(false);
    linkOwner_ = nullptr;
    if (NimBLEClient *up = linked())
    {
        up->disconnect();
        for (uint8_t i = 0; i < kReleaseTicks && holdsLink(up); i++)
        {
            vTaskDelay(pdMS_TO_TICKS(kEngineTickMs));
        }
        if (holdsLink(up))
        {
            client = up;
            resumeScan();
            return false;
        }
    }
    const uint8_t slot = tables_.pick(b);
    if (clients_[slot] == nullptr)
    {
        clients_[slot] = NimBLEDevice::createClient();
    }
    NimBLEClient *c = clients_[slot];
    client = c;
    c->setConnectTimeout(kConnectTimeoutS * 1000u);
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
    const uint32_t dialStart = millis();
    uint8_t dials = 0;
    dialling_.publish(&by);
    const bool fresh = !tables_.holds(slot, b);
    for (;;)
    {
        if (by.dialOvertaken() || stopping())
        {
            break;
        }
        if (c->connect(addrOf(b), fresh))
        {
            dialling_.publish(nullptr);
            tables_.connected(slot, b);
            linkOwner_ = &by;
            linkHandle_.set(c->getConnHandle());
            return true;
        }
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
        (void)ble_gap_conn_cancel();
    }
}

void BleCentral::release(BleSession &by)
{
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
    if (!started())
    {
        return true;
    }
    parkWanted_.set(true);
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
    bleBonds().hostStopped();
    NimBLEDevice::deinit(true);
    return true;
}

void BleCentral::resumeScan()
{
    if (scan_ != nullptr && appliedRuns_ && !scan_->isScanning())
    {
        scan_->start(0);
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
    p.itvl_min = 0x20;
    p.itvl_max = 0x40;
    return ble_gap_adv_start(BLE_OWN_ADDR_PUBLIC, nullptr, kWakeBroadcastMs, &p, &BleCentral::onBroadcastGap, nullptr) == 0;
}

int BleCentral::onBroadcastGap(struct ble_gap_event *ev, void *)
{
    if (ev->type == BLE_GAP_EVENT_CONNECT && ev->connect.status == 0)
    {
        (void)ble_gap_terminate(ev->connect.conn_handle, BLE_ERR_REM_USER_CONN_TERM);
    }
    return 0;
}

void BleCentral::publishScan(const BleScan &want)
{
    if (!started() || want == published_)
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
        setAllPowerTypes(setupLevel_);
        setupPower_ = true;
    }
    const bool listChanged = policyWhitelists(want.policy) && !(want.watched == appliedWatched_);
    if ((want.policy == applied_ && want.runs == appliedRuns_ && !listChanged) || scan_ == nullptr)
    {
        return;
    }
    scan_->stop();
    applied_ = want.policy;
    appliedRuns_ = want.runs;
    activeScan_.publish(policyActive(want.policy));
    if (want.runs)
    {
        applyWhitelist(want);
        appliedWatched_ = want.watched;
        scan_->setActiveScan(policyActive(want.policy));
        scan_->setWindow(policyWindowMs(want.policy));
        resumeScan();
    }
}

void BleCentral::applyWhitelist(const BleScan &want)
{
    if (!policyWhitelists(want.policy))
    {
        scan_->setFilterPolicy(BLE_HCI_SCAN_FILT_NO_WL);
        return;
    }
    while (NimBLEDevice::getWhiteListCount() > 0)
    {
        NimBLEDevice::whiteListRemove(NimBLEDevice::getWhiteListAddress(0));
    }
    BleBond b;
    for (uint8_t i = 0; want.watched.at(i, b); i++)
    {
        NimBLEDevice::whiteListAdd(addrOf(b));
    }
    scan_->setFilterPolicy(BLE_HCI_SCAN_FILT_USE_WL);
}

bool BleCentral::scanning() const
{
    return scan_ != nullptr && scan_->isScanning();
}

void BleCentral::onScanEnd(const NimBLEScanResults &, int)
{
    scanEnded_.set(true);
}

void BleCentral::onResult(const NimBLEAdvertisedDevice *d)
{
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
    adverts_.sendNewest(a);
}

#endif
