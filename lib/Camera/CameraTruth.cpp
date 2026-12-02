#include "CameraTruth.h"

CameraTruth::CameraTruth()
    : slot_(0), link_(CameraLinkState::Idle), anyStatus_(false), lastStatusAt_(0),
      recording_(), recordingSeconds_(), battery_(), remainingVideo_(), remainingPhotos_(),
      storage_(), mode_(), captureAt_(0), captureArmed_(false),
      stopDelivered_(false), recStop_(false), state_(CameraTruthState::CamOff)
{
}

bool CameraTruth::inPhotoMode() const
{
    // Photo and Burst, the modes whose Record is one shutter press.
    // Other is not one: the bridge cannot know whether the camera's own preset
    // captures a still, a burst or a sequence.
    return mode_.valid && (mode_.value == CameraMode::Photo || mode_.value == CameraMode::Burst);
}

bool CameraTruth::bridgeRecordsHere() const
{
    return mode_.valid && mode_.value == CameraMode::Video;
}

void CameraTruth::invalidateLive()
{
    // The stale threshold at 3 s: the timer, the battery and the storage
    // figures.
    recordingSeconds_.valid = false;
    battery_.valid = false;
    remainingVideo_.valid = false;
    remainingPhotos_.valid = false;
    storage_.valid = false;
}

void CameraTruth::invalidateAll()
{
    invalidateLive();
    recording_.valid = false;
    mode_.valid = false;
}

void CameraTruth::observeLink(uint8_t slot, CameraLinkState link, uint32_t now)
{
    // The link went: everything the camera said is history, and a stop
    // it might have made is not a stop it reported.
    const bool linkWent = link != CameraLinkState::Connected && link_ == CameraLinkState::Connected;
    // Or a different camera: a bind hands the pass from one camera to another,
    // as does Switch Camera, and a missed release must not let camera
    // A's battery, mode and recording be read as B's.
    const bool cameraChanged = slot != slot_;

    if (linkWent || cameraChanged)
    {
        invalidateAll();
        anyStatus_ = false;
        recStop_ = false;
        stopDelivered_ = false;
    }
    slot_ = slot;
    link_ = link;
    derive(now);
}

void CameraTruth::apply(const CameraTelemetry &t, uint32_t now)
{
    if (link_ != CameraLinkState::Connected)
    {
        return; // a report from a camera we are not holding is not ours
    }
    anyStatus_ = true;
    lastStatusAt_ = now;

    switch (t.field)
    {
    case CameraTelemetry::Field::Recording: {
        const bool now_recording = t.value != 0;
        const bool was_recording = recording_.valid && recording_.value;
        // The camera was recording and now says it is not, and the
        // bridge delivered no stop since it started -- the camera stopped.
        // A capture ending is not a recording ending: only a mode the bridge
        // records in can contradict a stop it delivered, else the camera would
        // be blamed for ending a capture it was never told to start.
        if (was_recording && !now_recording)
        {
            recStop_ = !stopDelivered_ && bridgeRecordsHere();
        }
        // A new recording supersedes the old stop. Only the transition does:
        // clearing on every repeat loses the anchor between the bridge's stop
        // being acknowledged and the camera reporting it, which would show a
        // stop the bridge sent as REC STOP.
        if (now_recording && !was_recording)
        {
            recStop_ = false;
            stopDelivered_ = false;
        }
        recording_.set(now_recording, now, t.source);
        break;
    }
    case CameraTelemetry::Field::RecordingSeconds:
        recordingSeconds_.set(t.value, now, t.source);
        break;
    case CameraTelemetry::Field::BatteryPercent:
        battery_.set((uint8_t)(t.value > 100 ? 100 : t.value), now, t.source);
        break;
    case CameraTelemetry::Field::RemainingVideoSeconds:
        remainingVideo_.set(t.value, now, t.source);
        break;
    case CameraTelemetry::Field::RemainingPhotos:
        remainingPhotos_.set(t.value, now, t.source);
        break;
    case CameraTelemetry::Field::Storage:
        storage_.set((CameraStorage)t.value, now, t.source);
        break;
    // Clamped like the battery, and because element 1 indexes its token table
    // by this value (OsdFormatter kModeIdle): an out-of-enum number would read
    // past the end. The static_assert there pins the table's length, this pins
    // the index. Other is the honest landing place.
    case CameraTelemetry::Field::Mode:
        mode_.set(t.value < kCameraModes ? (CameraMode)t.value : CameraMode::Other, now, t.source);
        break;
    }
    derive(now);
}

void CameraTruth::commandDelivered(CameraCommand c)
{
    // ANY delivered command clears it, Record or Mode. A command
    // the pilot sent is the pilot's acknowledgement of the stop.
    recStop_ = false;
    if (c == CameraCommand::ShutterOff)
    {
        stopDelivered_ = true; // a recording that ends now is the bridge's doing
    }
}

void CameraTruth::captureDelivered(uint32_t now)
{
    // A second press inside the window restarts it: the one-shot rule loses a
    // press only while one awaits acknowledgement, far shorter than 1.5 s.
    captureArmed_ = true;
    captureAt_ = now;
}

void CameraTruth::update(uint32_t now)
{
    derive(now);
}

void CameraTruth::derive(uint32_t now)
{
    // The capture latch's expiry, before the state is computed so the pass
    // that crosses 1.5 s stops showing PHO SHOT. The OSD's 100 ms state-change
    // latency bounds this end edge; the start carries up to one pass of slop
    // (the anchor is the pass that drains the acknowledgement), inside that
    // 100 ms at 10 Hz.
    if (captureArmed_ && now - captureAt_ >= kCaptureLatchMs)
    {
        captureArmed_ = false;
    }

    state_ = deriveState(now);

    // Losing the camera clears the latch, so a camera that returns
    // inside the window does not bring the token back as a second capture
    // (no camera facts when the camera is not there). Stated over the
    // answer, not per branch: deriveState() reaches the OFFLINE states from six
    // returns. Same set as cameraOsdView() blanks on.
    if (!cameraFactsValid(state_))
    {
        captureArmed_ = false;
    }
}

CameraTruthState CameraTruth::deriveState(uint32_t now)
{
    if (slot_ == 0)
    {
        return CameraTruthState::CamOff;
    }
    if (link_ == CameraLinkState::Connecting)
    {
        return CameraTruthState::Connecting;
    }
    if (link_ == CameraLinkState::Idle)
    {
        return CameraTruthState::CamLost; // selected, not held
    }
    if (!anyStatus_)
    {
        return CameraTruthState::Connecting; // held, but it has said nothing yet
    }

    const uint32_t age = now - lastStatusAt_;
    if (age > kLostMs)
    {
        invalidateAll();
        recStop_ = false; // A camera that fell silent did not "say so"
        return CameraTruthState::CamLost;
    }
    if (age > kStaleMs)
    {
        invalidateLive(); // The timer goes, so REC cannot linger
        return CameraTruthState::CamStale;
    }
    if (storage_.valid &&
        (storage_.value == CameraStorage::Removed || storage_.value == CameraStorage::Error))
    {
        return CameraTruthState::CamErr;
    }
    if (recording_.valid && recording_.value && !inPhotoMode())
    {
        return CameraTruthState::Rec;
    }
    if (!mode_.valid)
    {
        return CameraTruthState::Ready;
    }
    return inPhotoMode() ? CameraTruthState::Photo : CameraTruthState::Video;
}

CameraCapacity cameraCapacity(const CameraTruth &truth)
{
    CameraCapacity out;
    // No figure for a camera the bridge holds no current fact for.
    if (!cameraFactsValid(truth.state()))
    {
        return out;
    }

    // The OSD's element 2 is capacity for the current mode, and Other names
    // neither unit, so no figure is published in it at the producer, which
    // keeps it out of the Status tab's JSON too. A carried-over figure would be
    // a stale value presented as confirmed, which is never allowed. An
    // unreported mode is blank the same way.
    if (!truth.mode().valid)
    {
        return out;
    }
    switch (truth.mode().value)
    {
    // Burst shows the camera's own number in Photo's format, not a conversion.
    case CameraMode::Photo:
    case CameraMode::Burst:
        if (truth.remainingPhotos().valid)
        {
            out.valid = true;
            out.value = truth.remainingPhotos().value;
            out.unit = CameraCapacityUnit::Photos;
        }
        break;
    case CameraMode::Video:
        if (truth.remainingVideoSeconds().valid)
        {
            out.valid = true;
            out.value = truth.remainingVideoSeconds().value / 60;
            out.unit = CameraCapacityUnit::Minutes;
        }
        break;
    case CameraMode::Other:
        break;
    }
    return out;
}
