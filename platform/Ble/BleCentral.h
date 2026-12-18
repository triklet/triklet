#pragma once

#if defined(CB_CAMERA)

#include <stdint.h>

#include <NimBLEDevice.h>

#include "BleClients.h"
#include "CameraDrivers.h"
#include "CameraScan.h"
#include "CameraTask.h"
#include "RtosQueue.h"
#include "RtosWord.h"

class BleCentral : public NimBLEScanCallbacks
{
public:
    BleCentral();

    static const uint32_t kWorkerStackBytes = 6144;
    static const char *const kWorkerTaskName;

    static const uint8_t kSessions = CameraDrivers::kMax;

    static const uint8_t kNoSession = 0xFF;
    uint8_t attach(BleSession &session);

    CameraOps &commands() { return commands_; }
    bool started() const { return started_.get(); }

    static void refuseStoreWrites(bool refuse);

    void begin(int runLevel, int setupLevel);

    void localAddress(uint8_t out[6]) const;

    bool takeAdvert(BleAdvert &out) { return adverts_.receive(out, 0); }
    void publishScan(const BleScan &want);

    static const uint8_t kConnectTimeoutS = 5;

    bool connect(const BleBond &b, NimBLEClient *&client, BleSession &by);
    void abandonOvertakenDial();
    void resumeScan();
    bool broadcast(const uint8_t *data, uint8_t n);
    void release(BleSession &by);

    bool scanning() const;

    bool stop(uint32_t boundMs);

    bool radioQuiet() const { return !started() || quiet_.latest(false); }

    static const uint8_t kAdverts = 32;

private:
    static void workerEntry(void *self);
    void workerLoop();
    void applyPolicy();
    void applyWhitelist(const BleScan &want);

    void onResult(const NimBLEAdvertisedDevice *d) override;
    void onScanEnd(const NimBLEScanResults &results, int reason) override;
    static int onBroadcastGap(struct ble_gap_event *ev, void *arg);
    void noteQuiet();
    void sayQuiet(bool quiet);
    NimBLEClient *linked() const;

    NimBLEScan *scan_;
    NimBLEClient *clients_[kCameraClients];
    ClientTables tables_;
    BleSession *linkOwner_;
    RtosSnapshot<BleSession *> dialling_;
    RtosWord<bool> started_;

    BleSession *sessions_[kSessions];
    CameraOps commands_;
    uint8_t sessionCount_;

    BleScan published_;
    RtosSnapshot<BleScan> scanWanted_;
    int setupLevel_;
    bool setupPower_;
    BlePolicy applied_;
    bool appliedRuns_;
    BondList appliedWatched_;
    RtosSnapshot<bool> quiet_;
    bool quietSaid_;
    RtosSnapshot<bool> activeScan_;
    RtosWord<bool> scanEnded_;

    RtosWord<bool> parkWanted_;
    RtosWord<bool> parked_;
    bool stopping() const
    {
        return parkWanted_.get();
    }
    RtosWord<uint16_t> linkHandle_;

    RtosQueue<BleAdvert, kAdverts> adverts_;
};

#endif
