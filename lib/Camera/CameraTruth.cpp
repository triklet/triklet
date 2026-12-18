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
    return mode_.valid && (mode_.value == CameraMode::Photo || mode_.value == CameraMode::Burst);
}

bool CameraTruth::bridgeRecordsHere() const
{
    return mode_.valid && mode_.value == CameraMode::Video;
}

void CameraTruth::invalidateLive()
{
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
    const bool linkWent = link != CameraLinkState::Connected && link_ == CameraLinkState::Connected;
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
        return;
    }
    anyStatus_ = true;
    lastStatusAt_ = now;

    switch (t.field)
    {
    case CameraTelemetry::Field::Recording: {
        const bool now_recording = t.value != 0;
        const bool was_recording = recording_.valid && recording_.value;
        if (was_recording && !now_recording)
        {
            recStop_ = !stopDelivered_ && bridgeRecordsHere();
        }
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
    case CameraTelemetry::Field::Mode:
        mode_.set(t.value < kCameraModes ? (CameraMode)t.value : CameraMode::Other, now, t.source);
        break;
    }
    derive(now);
}

void CameraTruth::commandDelivered(CameraCommand c)
{
    recStop_ = false;
    if (c == CameraCommand::ShutterOff)
    {
        stopDelivered_ = true;
    }
}

void CameraTruth::captureDelivered(uint32_t now)
{
    captureArmed_ = true;
    captureAt_ = now;
}

void CameraTruth::update(uint32_t now)
{
    derive(now);
}

void CameraTruth::derive(uint32_t now)
{
    if (captureArmed_ && now - captureAt_ >= kCaptureLatchMs)
    {
        captureArmed_ = false;
    }

    state_ = deriveState(now);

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
        return CameraTruthState::CamLost;
    }
    if (!anyStatus_)
    {
        return CameraTruthState::Connecting;
    }

    const uint32_t age = now - lastStatusAt_;
    if (age > kLostMs)
    {
        invalidateAll();
        recStop_ = false;
        return CameraTruthState::CamLost;
    }
    if (age > kStaleMs)
    {
        invalidateLive();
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
    if (!cameraFactsValid(truth.state()))
    {
        return out;
    }

    if (!truth.mode().valid)
    {
        return out;
    }
    switch (truth.mode().value)
    {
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
