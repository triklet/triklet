#include "GoProDriver.h"

#include "CameraAdvert.h"
#include "CameraProfile.h"
#include "CameraTruth.h"

namespace
{
// The keep-alive, which counts toward the BLE duty-cycle ceiling; the vendor's
// best practice is one every 3 s.
const uint32_t kKeepAliveMs = 3000;

// The status poll. The camera pushes a status only on change (an idle HERO12
// pushed three times in three minutes) while the camera truth marks live fields
// stale after 3 s, so the live session asks again on this clock: three asks per
// stale window, so one lost answer shows nothing. Counts toward the duty-cycle
// ceiling. Derived so that retuning the stale window carries the poll with it.
const uint32_t kStatusPollMs = CameraTruth::kStaleMs / 3;

// Readiness: Get Hardware Info is re-sent at this pace until it answers success.
const uint32_t kReadyPollMs = 500;

// The whole handshake, not either step: a camera that never answers Get
// Hardware Info or the register response is a link that will never carry
// anything (a bonded GoPro sat in AwaitReady 129 s, 297 writes, no
// notification). The link is dropped and ActiveCamera reconnects to the same
// camera under the reconnect backoff.
//
// Derived from the camera truth: the link gets as long to become useful as it
// gives a silent camera before CAM LOST, so the two cannot disagree. At 10 s
// that is twenty readiness polls against ~1 s for a healthy handshake. The
// clock starts when the link is up, so a slow dial does not spend it.
//
// Connected is raised only at Session::Live, so a handshake that never finishes
// never resets the backoff; with this bound that is 11 s rising to 15 s per
// attempt, never a continuous reconnect loop.
const uint32_t kSessionTimeoutMs = CameraTruth::kLostMs;

// Get Preset Status is re-asked this often until a reply parses; the first ask
// is at Live. A reply that parses ends the asking even if it names neither
// preset.
const uint32_t kPresetRetryMs = 5000;

// The statuses registered for: the OSD's fields, and the mode that Record and
// Change Mode read.
const uint8_t kStatuses[] = {
    kGoProStatusEncoding,
    kGoProStatusEncodingSecs,
    kGoProStatusBatteryPct,
    kGoProStatusRemainVideo,
    kGoProStatusRemainPhotos,
    kGoProStatusStorage,
    kGoProStatusFlatmode,
};

// The flat mode maps to CameraMode in goproFlatModeToCameraMode (GoProProtocol).

// The sub mode a mode is given after the Photo group: Photo's single, Burst's
// burst. False for Video and Other.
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
    // The camera resolves Set Shutter against its own flatmode, so
    // Start and Still are the same wire here; the Nano is why the interface
    // tells them apart (CameraDriver::sendRecord).
    uint8_t frame[8];
    return write(Command, frame, goproBuildSetShutter(d != RecordDecision::Stop, frame, sizeof frame),
                 Frame::Command);
}

// Whichever way the link ended, the session starts again from nothing.
void GoProDriver::endSession()
{
    session_ = Session::None;
    cmdRx_.reset();
    queryRx_.reset();
    resetModeState();
}

// The base drops a stale connect before the dial, so its offer is never used.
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

// At each Up: after the connect, and again after a discovery replaced stored handles.
bool GoProDriver::beginSession(uint32_t now)
{
    trust_.up(now, (StoredHandles::Opened)openedHow());
    notif_.discard();
    reported_ = CameraModel::Unknown;
    unlisted_ = false;
    nextKeepAliveAt_ = now + kKeepAliveMs;
    sessionDeadline_ = now + kSessionTimeoutMs;
    sendHardwareInfo(now); // readiness: poll until the camera answers
    return true;
}

// Every link discovers its presets afresh.
void GoProDriver::resetModeState()
{
    presets_ = GoProPhotoPresets();
    presetsAnswered_ = false;
}

// The TLV id is the frame's own second byte (goproFrameGeneral puts the length
// first), so the reported id is the one that actually went out.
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
    // After the drain: a queued response can finish the handshake in this pass,
    // and judging first would drop a link that just became usable.

    // Stored handles the camera refused or answered nothing on are not offered
    // again this power-up; this link is discovered instead of dropped.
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
        // Records which step the camera left unanswered.
        const uint8_t unanswered =
            session_ == Session::AwaitReady ? kGoProIdGetHardwareInfo : kGoProIdRegisterStatuses;
        diag().noteRefusal(LinkDiag::Refusal::Unanswered, unanswered, 0, now);
        lose(CameraLinkEvent::Lost);
        return;
    }

    // The polls below wait for the camera task to write what is already posted.
    if (writing())
    {
        return;
    }

    if (session_ == Session::AwaitReady && (int32_t)(now - readyRetryAt_) >= 0)
    {
        sendHardwareInfo(now); // not ready yet: ask again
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

    // The first ask lands right after the register response: one harmless
    // duplicate rather than a second clock to arm at Live.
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
            continue; // malformed is discarded whole; partial waits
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
    if (r.id == kGoProIdGetHardwareInfo) // readiness, and the camera's own word on its model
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
    // The shutter and both preset loads answer here.
    const bool shutter = r.id == kGoProIdSetShutter;
    const bool mode = r.id == kGoProIdLoadPresetGroup || r.id == kGoProIdLoadPreset;
    const CameraCommand pending = inFlight();
    if (pending == CameraCommand::None || (!shutter && !mode) || mode != (pending == CameraCommand::Mode))
    {
        return;
    }

    if (!r.ok())
    {
        // Status 1 is error and 2 invalid parameter: 2 means our frame is
        // wrong; anything else is the camera declining, possibly a legitimate
        // state-dependent refusal. An undocumented code lands in Refused with
        // its byte kept.
        diag().failedWrite(r.status == 2 ? LinkDiag::Refusal::Protocol : LinkDiag::Refusal::Refused, r.id, r.status,
                           now);
    }
    // The group is in: a Photo or Burst change now sends its second step. A
    // preset's answer is the outcome; a sub mode is settled by the flat
    // mode the camera reports (statusSink).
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
        // Primary Storage: 0 OK, 1 full, 2 removed, 3 format error, 4 busy, 8
        // swapped. Swapped is a card that is fine; -1 (unknown) is not reported.
        if (v <= 4)
            self->pushTelemetry(CameraTelemetry::Field::Storage, v);
        else if (v == 8)
            self->pushTelemetry(CameraTelemetry::Field::Storage, (uint32_t)CameraStorage::Ok);
        break;
    case kGoProStatusFlatmode: {
        const CameraMode mode = goproFlatModeToCameraMode(v);
        self->pushTelemetry(CameraTelemetry::Field::Mode, (uint32_t)mode);
        // A push or a poll's answer; an unreached mode is left to the command timeout.
        if (self->subModeSent_ && self->inFlight() == CameraCommand::Mode && mode == self->modeWanted_)
        {
            self->settle(CameraCommandOutcome::Acked);
        }
        break;
    }
    default:
        break; // a status we did not ask for
    }
}

void GoProDriver::handleQueryResponse(const uint8_t *payload, uint16_t len, uint32_t now)
{
    // The preset-status reply. One that does not parse whole changes
    // nothing and is re-asked (kPresetRetryMs).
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
    // The register response, the pushes and the freshness poll's answer are all
    // a status walk.
    if (len < 2 || (payload[0] != kGoProIdRegisterStatuses && payload[0] != kGoProIdStatusPush &&
                    payload[0] != kGoProIdGetStatuses))
    {
        return;
    }
    if (payload[0] == kGoProIdRegisterStatuses && session_ == Session::Registering)
    {
        // The connect completes here, so Connected is raised here and not at
        // transport-up: the register response is the first thing the camera
        // has sent. ActiveCamera resets the reconnect backoff on Connected, so
        // a handshake that never finishes keeps escalating it.
        session_ = Session::Live;
        complete();
        // A sub-mode camera names no preset, so there is nothing to discover.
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

// Video is its group. Photo and Burst are the Photo group, then the preset
// inside it (the sequence measured from the host). Photo means single, since
// Burst is a mode of its own: the group alone returns to the last Photo preset,
// which after a Burst is the burst.
//
// With no single preset discovered Photo loads the group alone, and the
// camera's flat mode says what it became (a group left on burst reads BST
// READY). Burst with no burst preset is refused in sendMode.
//
// A sub-mode camera's Photo and Burst are the Photo group, then the sub mode.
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

// The discovered preset a mode loads after its group: Photo's single, Burst's
// burst. False for Video and for a preset not yet discovered.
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

// Burst is reached by its discovered preset or, on a sub-mode camera, by the sub mode.
bool GoProDriver::burstReachable() const
{
    return presets_.haveBurst || goproSelectsBySubMode(reported_);
}

bool GoProDriver::sendMode(CameraMode mode, uint32_t now)
{
    // Burst before its preset is known is refused and the press lost;
    // no command names the burst preset without its id.
    return (mode != CameraMode::Burst || burstReachable()) && CameraSession::sendMode(mode, now);
}

// The company id or the service, either alone, recognises a GoPro;
// the model is the number the manufacturer data carries
// and without a listed one it is shown by its maker's name.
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
