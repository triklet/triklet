#include "GoProDriver.h"

#include "CameraAdvert.h"
#include "CameraProfile.h"
#include "CameraTruth.h"

namespace
{
const uint32_t kKeepAliveMs = 3000;

const uint32_t kStatusPollMs = CameraTruth::kStaleMs / 3;

const uint32_t kReadyPollMs = 500;

const uint32_t kSessionTimeoutMs = CameraTruth::kLostMs;

const uint32_t kPresetRetryMs = 5000;

const uint8_t kStatuses[] = {
    kGoProStatusEncoding,
    kGoProStatusEncodingSecs,
    kGoProStatusBatteryPct,
    kGoProStatusRemainVideo,
    kGoProStatusRemainPhotos,
    kGoProStatusStorage,
    kGoProStatusFlatmode,
};

bool subModeFor(CameraMode mode, uint8_t &flat)
{
    flat = (uint8_t)(mode == CameraMode::Burst ? kGoProFlatPhotoBurst : kGoProFlatPhotoSingle);
    return mode == CameraMode::Photo || mode == CameraMode::Burst;
}

} // namespace

GoProDriver::GoProDriver()
    : session_(Session::None),
      nextKeepAliveAt_(0), nextStatusPollAt_(0), readyRetryAt_(0), sessionDeadline_(0),
      trust_(),
      offered_(), learned_(),
      presets_(), presetsAnswered_(false), reported_(CameraModel::Unknown), unlisted_(false), nextPresetAskAt_(0),
      modeWanted_(CameraMode::Other), subModeSent_(false),
      cmdRx_(), queryRx_()
{
}

void GoProDriver::begin()
{
    CameraSession::begin();
    offered_.begin();
    learned_.begin();
    notif_.begin();
}

bool GoProDriver::writeRecord(RecordDecision d)
{
    uint8_t frame[8];
    return write(Command, frame, goproBuildSetShutter(d != RecordDecision::Stop, frame, sizeof frame),
                 Frame::Command);
}

void GoProDriver::endSession()
{
    session_ = Session::None;
    cmdRx_.reset();
    queryRx_.reset();
    resetModeState();
}

void GoProDriver::offer(const CameraRecord &record)
{
    trust_.dialling(record.slot);
    CameraDetails offered;
    if (!cameraStoredDetails(record, offered))
    {
        trust_.forget(record.slot);
    }
    else if (!trust_.offers(record.slot))
    {
        offered = CameraDetails();
    }
    offered_.publish(offered);
}

bool GoProDriver::beginSession(uint32_t now)
{
    trust_.up(now, (StoredHandles::Opened)openedHow());
    notif_.discard();
    reported_ = CameraModel::Unknown;
    unlisted_ = false;
    nextKeepAliveAt_ = now + kKeepAliveMs;
    sessionDeadline_ = now + kSessionTimeoutMs;
    sendHardwareInfo(now);
    return true;
}

void GoProDriver::resetModeState()
{
    presets_ = GoProPhotoPresets();
    presetsAnswered_ = false;
}

bool GoProDriver::write(Handle which, const uint8_t *frame, uint8_t n, Frame of)
{
    return send(of, which, n >= 2 ? frame[1] : 0, frame, n);
}

void GoProDriver::sendHardwareInfo(uint32_t now)
{
    uint8_t frame[4];
    write(Command, frame, goproBuildGetHardwareInfo(frame, sizeof frame));
    session_ = Session::AwaitReady;
    readyRetryAt_ = now + kReadyPollMs;
}

void GoProDriver::update(uint32_t now)
{
    CameraSession::update(now);
    trust_.opened((StoredHandles::Opened)failedHow());
    Learned l;
    while (learned_.receive(l, 0))
    {
        cameraLearnedDetails(l.slot, l.details);
    }
}

void GoProDriver::wrote(bool ok)
{
    if (!ok)
    {
        trust_.refused();
    }
}

void GoProDriver::stepSession(uint32_t now)
{
    drainNotifications(now);

    if (trust_.rediscoverDue(now))
    {
        if (!rediscover())
        {
            lose(CameraLinkEvent::Lost);
        }
        return;
    }

    if (session_ != Session::Live && (int32_t)(now - sessionDeadline_) >= 0)
    {
        trust_.handshakeFailed();
        const uint8_t unanswered =
            session_ == Session::AwaitReady ? kGoProIdGetHardwareInfo : kGoProIdRegisterStatuses;
        diag().noteRefusal(LinkDiag::Refusal::Unanswered, unanswered, 0, now);
        lose(CameraLinkEvent::Lost);
        return;
    }

    if (writing())
    {
        return;
    }

    if (session_ == Session::AwaitReady && (int32_t)(now - readyRetryAt_) >= 0)
    {
        sendHardwareInfo(now);
    }

    if (session_ == Session::Live && !presetsAnswered_ && (int32_t)(now - nextPresetAskAt_) >= 0)
    {
        askPresets(now);
    }

    if ((int32_t)(now - nextKeepAliveAt_) >= 0)
    {
        nextKeepAliveAt_ = now + kKeepAliveMs;
        uint8_t frame[8];
        write(Settings, frame, goproBuildKeepAlive(frame, sizeof frame));
    }

    if (session_ == Session::Live && (int32_t)(now - nextStatusPollAt_) >= 0)
    {
        nextStatusPollAt_ = now + kStatusPollMs;
        uint8_t frame[24];
        write(Query, frame, goproBuildGetStatuses(kStatuses, sizeof kStatuses, frame, sizeof frame));
    }
}

void GoProDriver::drainNotifications(uint32_t now)
{
    Notifications::Record n;
    while (notif_.take(n))
    {
        trust_.heard();
        const bool command = n.channel == CommandRsp;
        GoProReassemblerBase &rx = command ? static_cast<GoProReassemblerBase &>(cmdRx_) : queryRx_;
        if (!rx.feed(n.data, n.len) || !rx.complete())
        {
            continue;
        }
        if (command)
        {
            handleCommandResponse(rx.payload(), rx.length(), now);
        }
        else
        {
            handleQueryResponse(rx.payload(), rx.length(), now);
        }
        rx.reset();
    }
}

void GoProDriver::handleCommandResponse(const uint8_t *payload, uint16_t len, uint32_t now)
{
    GoProCommandResponse r;
    if (!goproParseCommandResponse(payload, len, r))
    {
        return;
    }
    if (r.id == kGoProIdGetHardwareInfo)
    {
        if (r.ok() && session_ == Session::AwaitReady)
        {
            uint32_t id = 0;
            if (goproParseHardwareModel(payload, len, id))
            {
                reported_ = cameraModelReported(protocol(), id);
                unlisted_ = reported_ == CameraModel::Unknown;
            }
            uint8_t frame[24];
            write(Query, frame, goproBuildRegisterStatuses(kStatuses, sizeof kStatuses, frame, sizeof frame));
            session_ = Session::Registering;
        }
        return;
    }
    const bool shutter = r.id == kGoProIdSetShutter;
    const bool mode = r.id == kGoProIdLoadPresetGroup || r.id == kGoProIdLoadPreset;
    const CameraCommand pending = inFlight();
    if (pending == CameraCommand::None || (!shutter && !mode) || mode != (pending == CameraCommand::Mode))
    {
        return;
    }

    if (!r.ok())
    {
        diag().failedWrite(r.status == 2 ? LinkDiag::Refusal::Protocol : LinkDiag::Refusal::Refused, r.id, r.status,
                           now);
    }
    uint8_t frame[12];
    uint8_t n = 0;
    uint8_t flat = 0;
    uint32_t preset = 0;
    if (r.ok() && r.id == kGoProIdLoadPresetGroup)
    {
        subModeSent_ = goproSelectsBySubMode(reported_) && subModeFor(modeWanted_, flat);
        if (subModeSent_)
        {
            n = goproBuildSetSubMode(flat, frame, sizeof frame);
        }
        else if (presetFor(modeWanted_, preset))
        {
            n = goproBuildLoadPreset(preset, frame, sizeof frame);
        }
    }
    if (n > 0)
    {
        if (!write(subModeSent_ ? Settings : Command, frame, n, Frame::Command))
        {
            settle(CameraCommandOutcome::Failed);
        }
        return;
    }
    settle(r.ok() ? CameraCommandOutcome::Acked : CameraCommandOutcome::Refused);
}

void GoProDriver::statusSink(void *ctx, uint8_t id, const uint8_t *value, uint8_t len)
{
    GoProDriver *self = (GoProDriver *)ctx;
    const uint32_t v = goproReadUint(value, len);
    switch (id)
    {
    case kGoProStatusEncoding:
        self->pushTelemetry(CameraTelemetry::Field::Recording, v != 0);
        break;
    case kGoProStatusEncodingSecs:
        self->pushTelemetry(CameraTelemetry::Field::RecordingSeconds, v);
        break;
    case kGoProStatusBatteryPct:
        self->pushTelemetry(CameraTelemetry::Field::BatteryPercent, v);
        break;
    case kGoProStatusRemainVideo:
        self->pushTelemetry(CameraTelemetry::Field::RemainingVideoSeconds, v);
        break;
    case kGoProStatusRemainPhotos:
        self->pushTelemetry(CameraTelemetry::Field::RemainingPhotos, v);
        break;
    case kGoProStatusStorage:
        if (v <= 4)
            self->pushTelemetry(CameraTelemetry::Field::Storage, v);
        else if (v == 8)
            self->pushTelemetry(CameraTelemetry::Field::Storage, (uint32_t)CameraStorage::Ok);
        break;
    case kGoProStatusFlatmode: {
        const CameraMode mode = goproFlatModeToCameraMode(v);
        self->pushTelemetry(CameraTelemetry::Field::Mode, (uint32_t)mode);
        if (self->subModeSent_ && self->inFlight() == CameraCommand::Mode && mode == self->modeWanted_)
        {
            self->settle(CameraCommandOutcome::Acked);
        }
        break;
    }
    default:
        break;
    }
}

void GoProDriver::handleQueryResponse(const uint8_t *payload, uint16_t len, uint32_t now)
{
    if (len >= 2 && payload[0] == kGoProFeatureQuery && payload[1] == kGoProActionPresetStatus)
    {
        GoProPhotoPresets found;
        if (goproFindPhotoPresets(payload + 2, (uint16_t)(len - 2), found))
        {
            presets_ = found;
            presetsAnswered_ = true;
        }
        return;
    }
    if (len < 2 || (payload[0] != kGoProIdRegisterStatuses && payload[0] != kGoProIdStatusPush &&
                    payload[0] != kGoProIdGetStatuses))
    {
        return;
    }
    if (payload[0] == kGoProIdRegisterStatuses && session_ == Session::Registering)
    {
        session_ = Session::Live;
        complete();
        presetsAnswered_ = goproSelectsBySubMode(reported_);
        if (!presetsAnswered_)
        {
            askPresets(now);
        }
    }
    goproParseStatusValues(payload, len, statusSink, this);
}

void GoProDriver::askPresets(uint32_t now)
{
    nextPresetAskAt_ = now + kPresetRetryMs;
    uint8_t frame[12];
    write(Query, frame, goproBuildGetPresetStatus(frame, sizeof frame));
}

bool GoProDriver::writeMode(CameraMode mode)
{
    modeWanted_ = mode;
    subModeSent_ = false;
    const bool known = mode == CameraMode::Video || mode == CameraMode::Photo ||
                       (mode == CameraMode::Burst && burstReachable());
    const uint16_t group = mode == CameraMode::Video ? kGoProPresetGroupVideo : kGoProPresetGroupPhoto;
    uint8_t frame[8];
    return known && write(Command, frame, goproBuildLoadPresetGroup(group, frame, sizeof frame), Frame::Command);
}

bool GoProDriver::presetFor(CameraMode mode, uint32_t &id) const
{
    switch (mode)
    {
    case CameraMode::Photo:
        id = presets_.single;
        return presets_.haveSingle;
    case CameraMode::Burst:
        id = presets_.burst;
        return presets_.haveBurst;
    case CameraMode::Video:
    case CameraMode::Other:
        break;
    }
    return false;
}

bool GoProDriver::burstReachable() const
{
    return presets_.haveBurst || goproSelectsBySubMode(reported_);
}

bool GoProDriver::sendMode(CameraMode mode, uint32_t now)
{
    return (mode != CameraMode::Burst || burstReachable()) && CameraSession::sendMode(mode, now);
}

AdvertIdentity GoProDriver::advertIdentity(const AdvertFacts &f) const
{
    if (!goproClassifyManufacturer(f.mfr, f.mfrLen) && !f.advertises(kGoProServiceUuid16))
    {
        return AdvertIdentity();
    }
    uint32_t id = 0;
    const CameraModel m = goproAdvertisedModel(f.mfr, f.mfrLen, id) ? cameraModelAdvertised(CameraMaker::GoPro, id)
                                                                    : CameraModel::Unknown;
    return AdvertIdentity(CameraMaker::GoPro, m);
}

CameraReadiness GoProDriver::advertReadiness(const AdvertFacts &f) const
{
    bool awake = false;
    if (!goproAdvertisedAwake(f.mfr, f.mfrLen, awake))
    {
        return CameraReadiness::Unknown;
    }
    return awake ? CameraReadiness::Awake : CameraReadiness::Asleep;
}
