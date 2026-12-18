#pragma once

#include <stdint.h>

#include "CameraDriver.h"
#include "CameraMode.h"

enum class CameraTruthState : uint8_t
{
    CamOff,
    Connecting,
    Ready,
    Photo,
    Video,
    Rec,
    CamStale,
    CamLost,
    CamErr,
};

inline const char *cameraTruthStateName(CameraTruthState s)
{
    switch (s)
    {
    case CameraTruthState::CamOff:
        return "CamOff";
    case CameraTruthState::Connecting:
        return "Connecting";
    case CameraTruthState::Ready:
        return "Ready";
    case CameraTruthState::Photo:
        return "Photo";
    case CameraTruthState::Video:
        return "Video";
    case CameraTruthState::Rec:
        return "Rec";
    case CameraTruthState::CamStale:
        return "CamStale";
    case CameraTruthState::CamLost:
        return "CamLost";
    case CameraTruthState::CamErr:
        return "CamErr";
    }
    return "?";
}

inline bool cameraFactsValid(CameraTruthState s)
{
    switch (s)
    {
    case CameraTruthState::Ready:
    case CameraTruthState::Photo:
    case CameraTruthState::Video:
    case CameraTruthState::Rec:
    case CameraTruthState::CamErr:
        return true;
    case CameraTruthState::CamOff:
    case CameraTruthState::Connecting:
    case CameraTruthState::CamStale:
    case CameraTruthState::CamLost:
        return false;
    }
    return false;
}

template <typename T>
struct Tracked
{
    T value;
    bool valid;
    uint32_t lastUpdated;
    uint8_t source;
    Tracked()
        : value(), valid(false), lastUpdated(0), source(0) {}
    void set(T v, uint32_t now, uint8_t src = 0)
    {
        value = v;
        valid = true;
        lastUpdated = now;
        source = src;
    }
};

class CameraTruth
{
public:
    static const uint32_t kStaleMs = 3000;
    static const uint32_t kLostMs = 10000;

    static const uint32_t kCaptureLatchMs = 1500;

    CameraTruth();

    void observeLink(uint8_t slot, CameraLinkState link, uint32_t now);

    void apply(const CameraTelemetry &t, uint32_t now);

    void commandDelivered(CameraCommand c);

    void captureDelivered(uint32_t now);

    void update(uint32_t now);

    CameraTruthState state() const { return state_; }

    bool recStop() const { return recStop_; }

    bool capturing() const { return captureArmed_; }

    const Tracked<bool> &recording() const { return recording_; }
    const Tracked<uint32_t> &recordingSeconds() const { return recordingSeconds_; }
    const Tracked<uint8_t> &batteryPercent() const { return battery_; }
    const Tracked<uint32_t> &remainingVideoSeconds() const { return remainingVideo_; }
    const Tracked<uint32_t> &remainingPhotos() const { return remainingPhotos_; }
    const Tracked<CameraStorage> &storage() const { return storage_; }
    const Tracked<CameraMode> &mode() const { return mode_; }

    bool commandable() const { return cameraFactsValid(state_); }

private:
    bool inPhotoMode() const;

    bool bridgeRecordsHere() const;

    void invalidateLive();
    void invalidateAll();
    CameraTruthState deriveState(uint32_t now);
    void derive(uint32_t now);

    uint8_t slot_;
    CameraLinkState link_;
    bool anyStatus_;
    uint32_t lastStatusAt_;

    Tracked<bool> recording_;
    Tracked<uint32_t> recordingSeconds_;
    Tracked<uint8_t> battery_;
    Tracked<uint32_t> remainingVideo_;
    Tracked<uint32_t> remainingPhotos_;
    Tracked<CameraStorage> storage_;
    Tracked<CameraMode> mode_;

    uint32_t captureAt_;
    bool captureArmed_;

    bool stopDelivered_;
    bool recStop_;

    CameraTruthState state_;
};

CameraCapacity cameraCapacity(const CameraTruth &truth);
