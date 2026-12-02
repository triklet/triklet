#pragma once

// The one BLE central: NimBLE stack, worker task, scan and clients. Drivers
// keep only their protocol sessions; the scan serves every model, so it lives
// here.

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

    static const uint32_t kWorkerStackBytes = 6144; // NimBLE GATT calls use the caller's stack
    static const char *const kWorkerTaskName;

    static const uint8_t kSessions = CameraDrivers::kMax;

    // Before begin() only; kNoSession when full or already begun.
    static const uint8_t kNoSession = 0xFF;
    uint8_t attach(BleSession &session);

    CameraOps &commands() { return commands_; }
    bool started() const { return started_; }

    // Any task. While refused, every write to and delete from the stack's store
    // fails, so nothing reaches flash: a pairing completes without its bond
    // being kept, and no held bond is removed. Allowed until a build says
    // otherwise.
    static void refuseStoreWrites(bool refuse);

    // Once. The worker starts scanning when a published BleScan asks for it.
    // The levels are esp_power_level_t ordinals: RUN's now, SETUP's from the
    // first scan that asks for it.
    void begin(int runLevel, int setupLevel);

    // Stack byte order; valid once the stack is up.
    void localAddress(uint8_t out[6]) const;

    // Loop task, oldest first.
    bool takeAdvert(BleAdvert &out) { return adverts_.receive(out, 0); }
    // Applied by the worker, so scan start/stop stays on the task that
    // connects.
    void publishScan(const BleScan &want);

    static const uint8_t kConnectTimeoutS = 5; // ActiveCamera spaces the retries

    // Worker task. Blocks until up or kConnectTimeoutS, redialling inside that
    // bound (BleDial.h); `by` then owns the link. One link at a time, so a
    // connect ends any link held: waiting for the other session's release would
    // deadlock, since one worker steps both.
    //
    // NimBLE's connect() stops the scan. It is restored here on failure, by
    // resumeScan() after GATT setup, by release(), or under SETUP_PAIRING by
    // the policy after the bind.
    bool connect(const BleBond &b, NimBLEClient *&client, BleSession &by);
    // Loop task: cancels a dial whose session has since disconnected, so Switch
    // Camera does not wait out the timeout.
    void abandonOvertakenDial();
    void resumeScan();
    // Worker task, non-blocking: an ADV_IND every 20-40 ms for
    // kWakeBroadcastMs, beside the scan. False while one is on the air or the
    // scan is suspended. Inbound connections are closed as they open.
    bool broadcast(const uint8_t *data, uint8_t n);
    // Resumes the scan, and drops the link only if `by` holds it: a release can
    // arrive after the connect that replaced it.
    void release(BleSession &by);

    bool scanning() const; // sampled on read

    // For good: cancels any dial, closes any link, parks the worker at the top
    // of its next turn and, once it has, stops the stack. Any task but the
    // worker's, with the loop task's half of the sessions already still. False
    // when the worker has not parked within boundMs: the stack is then left up,
    // since stopping it would free the client a GATT call still holds.
    bool stop(uint32_t boundMs);

    // No scan, link, dial or broadcast; true with no worker. Either task.
    bool radioQuiet() const { return !started_ || quiet_.latest(false); }

    static const uint8_t kAdverts = 32; // a dropped advert is heard again

private:
    static void workerEntry(void *self);
    void workerLoop();
    void applyPolicy(); // worker task
    void applyWhitelist(const BleScan &want);

    void onResult(const NimBLEAdvertisedDevice *d) override;
    static int onBroadcastGap(struct ble_gap_event *ev, void *arg);
    void noteQuiet();
    void sayQuiet(bool quiet);
    NimBLEClient *linked() const;

    NimBLEScan *scan_;
    // Worker task only.
    NimBLEClient *clients_[kCameraClients];
    ClientTables tables_;
    BleSession *linkOwner_;
    RtosSnapshot<BleSession *> dialling_; // worker writer, loop reader
    bool started_;                        // loop task only

    BleSession *sessions_[kSessions];
    CameraOps commands_;
    uint8_t sessionCount_;

    BleScan published_;                // loop task only
    RtosSnapshot<BleScan> scanWanted_; // loop writer, worker and host readers
    int setupLevel_;                   // written by begin() before the worker starts
    // Worker only.
    bool setupPower_; // SETUP's transmit level is set
    BlePolicy applied_;
    bool appliedRuns_;
    BondList appliedWatched_;  // the controller's whitelist
    RtosSnapshot<bool> quiet_; // worker writer, any reader
    bool quietSaid_;
    RtosSnapshot<bool> activeScan_; // worker writer, host reader

    // stop()'s writer, worker reader; then the worker's answer.
    RtosWord<bool> parkWanted_;
    RtosWord<bool> parked_;
    bool stopping() const
    {
        return parkWanted_.get();
    }
    // The link's handle, so stop() can close it from another task. Worker
    // writer.
    RtosWord<uint16_t> linkHandle_;

    // Host-task writer, loop-task reader.
    RtosQueue<BleAdvert, kAdverts> adverts_;
};

#endif // CB_CAMERA
