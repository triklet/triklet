#include <Arduino.h>
#include <esp_system.h>

#include "BoardRestart.h"
#include "FcSerial.h"
#include "Maintenance.h"
#include "setupEntryService.h"
#include "targetIdentity.h"

#if defined(CB_MAINT_BENCH)
#include <esp_wifi.h>

#if defined(CB_CAMERA)
#include <NimBLEDevice.h>

#include "BleBonds.h"
#include "cameraService.h"
#endif

#include "NvsEvidence.h"
#include "bridgeState.h"
#include "loopStats.h"
#include "generated/target.h"
#include "Ota.h"
#endif

MaintHealth maintHealth()
{
    return {(uint8_t)esp_reset_reason(), (uint16_t)(esp_get_free_heap_size() / 1024),
            (uint16_t)(esp_get_minimum_free_heap_size() / 1024)};
}

// GET_INFO names the image by its target.
uint8_t maintInfo(uint8_t *out, uint8_t cap)
{
    const char *image = targetName();
    uint8_t n = 0;
    while (image[n] != '\0' && n < cap)
    {
        out[n] = (uint8_t)image[n];
        n++;
    }
    return n;
}

// The host command's Setup-entry authority: OK where the request was captured
// inside the entry window and LATE where it was not, answered before it is
// validated because the FC is in passthrough and silent.
uint8_t maintRequestSetup()
{
    return requestSetupEntry(SetupAuthority::HostCommand, millis()) ? kMaintOk : kMaintLate;
}

#if defined(CB_MAINT_BENCH)
uint8_t maintPrepareBootOther()
{
    const OtaBootOther r = benchOtaBootOther();
    return r == OtaBootOther::Ok            ? kMaintOk
           : r == OtaBootOther::NoOtherSlot ? kMaintNoOtherSlot
                                            : kMaintBadImage;
}

uint8_t maintSeedNvs()
{
    return NvsEvidence::seed();
}

uint8_t maintCorruptNvs()
{
    return NvsEvidence::seedCorrupt();
}

uint8_t maintUnreachableNvs()
{
    return NvsEvidence::seedUnreachable();
}

uint8_t maintVerifyNvs(uint8_t *out, uint8_t cap)
{
    return NvsEvidence::verify(out, cap);
}

// The BLE transmit power, read back so a bench run can check it is the
// generated one. The layout is Maintenance.h's: the default type's read, the
// target's dBm and level, then the advertising and scan reads. Both halves,
// because the question is whether the controller agrees with the target;
// three reads, because BleCentral sets three types. The target's half is the
// mode's: RUN's level, or SETUP's.
uint8_t maintBleTxPower(uint8_t *out, uint8_t cap)
{
    if (cap < 5)
    {
        return 0;
    }
#if defined(CB_CAMERA)
    // The pinned NimBLE maps each part's whole ladder relative to its own
    // ESP_PWR_LVL_N0 and answers 0xFF for a type the controller would not
    // report. Passed through, so the host sees -1, never a plausible number.
    out[0] = (uint8_t)(int8_t)NimBLEDevice::getPower(NimBLETxPowerType::Connection);
    out[3] = (uint8_t)(int8_t)NimBLEDevice::getPower(NimBLETxPowerType::Advertise);
    out[4] = (uint8_t)(int8_t)NimBLEDevice::getPower(NimBLETxPowerType::Scan);
#else
    out[0] = out[3] = out[4] = (uint8_t)kBleTxPowerUnread;
#endif
    const bool setup = bridgeMode() == BridgeMode::Setup;
    out[1] = (uint8_t)(int8_t)(setup ? CB_BLE_TX_POWER_SETUP_DBM : CB_BLE_TX_POWER_DBM);
    out[2] = (uint8_t)(setup ? CB_BLE_TX_POWER_SETUP_LEVEL : CB_BLE_TX_POWER_LEVEL);
    return 5;
}

// The core's clock: { MHz read, the target's RUN MHz, the build MHz }. Read
// from the core so a run tells "the call was made" from "the core took it".
// The channel answers only after BOOT, so the RUN value is the one to match.
uint8_t maintCpuClock(uint8_t *out, uint8_t cap)
{
    if (cap < 3)
    {
        return 0;
    }
    out[0] = (uint8_t)getCpuFrequencyMhz();
    out[1] = (uint8_t)CB_RUN_CPU_MHZ;
    out[2] = (uint8_t)CB_CPU_MHZ;
    return 3;
}

// The loop's last whole second: { passes lo, hi, worst gap ms lo, hi }.
uint8_t maintLoopStats(uint8_t *out, uint8_t cap)
{
    if (cap < 4)
    {
        return 0;
    }
    const LoopStats s = ::loopStats();
    out[0] = (uint8_t)(s.passesPerSecond & 0xFF);
    out[1] = (uint8_t)(s.passesPerSecond >> 8);
    out[2] = (uint8_t)(s.worstGapMs & 0xFF);
    out[3] = (uint8_t)(s.worstGapMs >> 8);
    return 4;
}

// The bond store as the stack lists it, and its last removal: { bonds,
// removals, the store's code, scan running at the call, the resolving list's
// code lo, hi }. Read after a Remove on the Setup page, so the removal is seen
// with the scan state it ran under.
uint8_t maintBondStore(uint8_t *out, uint8_t cap)
{
    if (cap < 6)
    {
        return 0;
    }
#if defined(CB_CAMERA)
    const BleBonds::Removal &r = bleBonds().lastRemoval();
    out[0] = bleBonds().count();
    out[1] = r.attempts;
    out[2] = (uint8_t)r.rc;
    out[3] = r.scanActive ? 1 : 0;
    out[4] = (uint8_t)(r.pvcyRc & 0xFF);
    out[5] = (uint8_t)(r.pvcyRc >> 8);
#else
    out[0] = kBondStoreUnread;
    out[1] = out[2] = out[3] = out[4] = out[5] = 0;
#endif
    return 6;
}

uint8_t maintCameraCommand(uint8_t target)
{
#if defined(CB_CAMERA)
    const uint32_t now = millis();
    if (target == kMaintCameraRecord)
    {
        return cameraRecordPress(now) ? kMaintOk : kMaintRefused;
    }
    const CameraMode mode = (CameraMode)target;
    if (!cameraModeCanonical(mode))
    {
        return kMaintBadArgument;
    }
    return cameraModeRegion(kCameraCanonicalModeMask, mode, now) ? kMaintOk : kMaintRefused;
#else
    (void)target;
    return kMaintNoCamera;
#endif
}

// { model, link, truth state, mode, recording }.
uint8_t maintCameraState(uint8_t *out, uint8_t cap)
{
    if (cap < 5)
    {
        return 0;
    }
#if defined(CB_CAMERA)
    const CameraRecord *r = cameraActiveRecord();
    const CameraTruth &t = cameraTruth();
    out[0] = r != nullptr ? (uint8_t)r->model : 0;
    out[1] = (uint8_t)cameraActiveLink();
    out[2] = (uint8_t)t.state();
    out[3] = t.mode().valid ? (uint8_t)t.mode().value : kCameraModeUnknown;
    out[4] = t.recording().valid ? (uint8_t)(t.recording().value ? 1 : 0) : kCameraRecordingUnknown;
#else
    out[0] = kCameraStateUnread;
    out[1] = out[2] = out[3] = out[4] = 0;
#endif
    return 5;
}

// The Setup AP's channel bandwidth (required to be 20 MHz), read back from the
// device: { MHz, the refusal's low byte }. Before the AP is raised the IDF has
// no interface to describe and refuses with ESP_ERR_WIFI_NOT_INIT; that is a
// reading, not a failure, and the refusal is carried so the run can tell "not
// up" from "up and 40 MHz".
uint8_t maintApBandwidth(uint8_t *out, uint8_t cap)
{
    if (cap < 2)
    {
        return 0;
    }
    wifi_bandwidth_t bw = WIFI_BW_HT20;
    const esp_err_t rc = esp_wifi_get_bandwidth(WIFI_IF_AP, &bw);
    if (rc != ESP_OK)
    {
        out[0] = kApBandwidthUnread;
        out[1] = (uint8_t)(rc & 0xFF);
        return 2;
    }
    out[0] = bw == WIFI_BW_HT20 ? 20 : bw == WIFI_BW_HT40 ? 40
                                                          : kApBandwidthUnread;
    out[1] = 0;
    return 2;
}
#endif

// The reply drains, the device restarts, and the FC is not touched.
void maintRestart()
{
    fcSerial().flush();
    boardRestart();
}
