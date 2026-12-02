#pragma once

#include <stdint.h>

#include "CameraDriver.h"
#include "CameraMode.h"

// What the camera has confirmed and how fresh it is; the OSD never shows REC
// because a press was made. Silence ages the live fields out at 3 s and
// everything at 10 s. Pure, clock passed in; the collapse of CONNECTING, CAM
// STALE and CAM LOST into OFFLINE is cameraOsdView()'s.

enum class CameraTruthState : uint8_t
{
    CamOff,     // no camera paired, or none selected
    Connecting, // a connect is in flight, or connected with no status yet
    Ready,      // connected, fresh, mode not yet known
    Photo,      // idle in Photo or Burst -- the modes whose Record is one shutter press
    Video,      // idle in Video, and also in CameraMode::Other, which has no state
                // of its own (the OSD says OTH); commandable() stays true so a
                // Mode control leads back out
    Rec,        // camera-confirmed recording
    CamStale,   // No status for > 3 s
    CamLost,    // No status for > 10 s, or disconnected
    CamErr,     // camera-reported error (storage removed or errored)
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

// Is the active camera connected and providing current state? The one
// definition, read by the OFFLINE collapse, the capture latch and
// commandable(). CAM ERR is true: an errored camera is reporting and takes
// commands. One switch, so a new state forces a decision (-Werror=switch).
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
    uint8_t source; // CameraTelemetry::source of the value held, not of the last frame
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

    // The bridge's own duration: cameras' capture signals vary too widely to
    // use.
    static const uint32_t kCaptureLatchMs = 1500;

    CameraTruth();

    // Every pass. Slot 0 is CAM OFF; Idle with a camera selected is a loss.
    // Keyed to the slot so a changed camera resets the fields even if the
    // disconnect edge was never observed.
    void observeLink(uint8_t slot, CameraLinkState link, uint32_t now);

    // An unparsable frame never arrives here, so it ages like silence.
    void apply(const CameraTelemetry &t, uint32_t now);

    // Any delivered command clears REC STOP; a delivered shutter is what REC
    // STOP compares against.
    void commandDelivered(CameraCommand c);

    // A still was acknowledged; the latch runs from `now`. Told by the caller
    // because ShutterOn carries a clip start and a still alike, and mode_ may
    // have changed by the acknowledgement.
    void captureDelivered(uint32_t now);

    // Ages the fields. Call every pass after the inputs above.
    void update(uint32_t now);

    CameraTruthState state() const { return state_; }

    // The camera stopped without the bridge asking. Only while connected and
    // reporting not recording; OFFLINE is never REC STOP.
    bool recStop() const { return recStop_; }

    // A delivered still acknowledged less than kCaptureLatchMs ago; not aged
    // with the fields.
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
    // The camera reports "encoding" around a still as well, so in a photo mode
    // it is a capture, not a recording.
    bool inPhotoMode() const;

    // A mode the bridge sends ShutterOff in, the gate on REC STOP; read with
    // recordDecision(). Other and an unreported mode are not, so a preset
    // finishing its own capture reads as a stop.
    bool bridgeRecordsHere() const;

    void invalidateLive();
    void invalidateAll();
    // Not pure: the ageing branches invalidate the fields they age out.
    CameraTruthState deriveState(uint32_t now);
    void derive(uint32_t now);

    uint8_t slot_; // the camera every field below describes; 0 is none
    CameraLinkState link_;
    bool anyStatus_; // a status has arrived on this connection
    uint32_t lastStatusAt_;

    Tracked<bool> recording_;
    Tracked<uint32_t> recordingSeconds_;
    Tracked<uint8_t> battery_;
    Tracked<uint32_t> remainingVideo_;
    Tracked<uint32_t> remainingPhotos_;
    Tracked<CameraStorage> storage_;
    Tracked<CameraMode> mode_;

    // Ahead of the bools so the flags share the padding.
    uint32_t captureAt_;
    bool captureArmed_;

    // A stop delivered since the camera was last seen recording; without one,
    // an ending recording is the camera's doing.
    bool stopDelivered_;
    bool recStop_;

    CameraTruthState state_;
};

// The remaining capacity in the current mode's unit; blank with no current fact
// or in Other.
CameraCapacity cameraCapacity(const CameraTruth &truth);
