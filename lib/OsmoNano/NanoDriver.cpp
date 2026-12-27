#include "NanoDriver.h"

#include <string.h>

#include "CameraAdvert.h"
#include "DjiAdvert.h"

namespace
{
const uint32_t kPairingTimeoutMs = 2000;

bool isCommandAnswer(uint8_t cmdId)
{
    return cmdId == kDumlIdRecord || cmdId == kDumlIdShootPhoto || cmdId == kDumlIdSetMode ||
           cmdId == kDumlIdPhotoSubMode;
}
} // namespace

const char *const NanoDriver::kPairingToken = "osmo";

void NanoDriver::localAddress(const uint8_t addr[6])
{
    dumlBridgeIdentifier(addr, identifier_, (uint8_t)sizeof identifier_);
}

NanoDriver::NanoDriver()
    : seq_(0), pendingSeq_(0), identifier_(), paramPushAt_(0),
      subMode_(DumlPhotoSubMode::Unknown), dial_(0xFF), subWanted_(DumlPhotoSubMode::Unknown),
      session_(Session::None),
      pairingDeadline_(0)
{
}

void NanoDriver::begin()
{
    CameraSession::begin();
    notif_.begin();
}

void NanoDriver::sessionLive()
{
    session_ = Session::Live;
    complete();
}

bool NanoDriver::beginSession(uint32_t now)
{
    notif_.discard();
    seq_ = 1;
    uint8_t frame[64];
    uint16_t n = 0;

    if (!dumlBuildSessionOpen(seq_++, frame, sizeof frame, n) || !write(frame, n, kDumlIdSessionOpen))
    {
        return false;
    }
    if (!dumlBuildWake(seq_++, frame, sizeof frame, n) || !write(frame, n, kDumlIdWake))
    {
        return false;
    }
    const char *identifier = pairingIdentifier();
    if (identifier[0] == '\0' ||
        !dumlBuildSetPairingPin(identifier, kPairingToken, seq_++, frame, sizeof frame, n) ||
        !write(frame, n, kDumlIdSetPairingPin))
    {
        return false;
    }
    session_ = Session::AwaitPairing;
    pairingDeadline_ = now + kPairingTimeoutMs;
    return true;
}

void NanoDriver::endSession()
{
    session_ = Session::None;
    paramPushAt_ = 0;
    resetModeState();
}

void NanoDriver::wrote(bool ok)
{
    if (session_ == Session::AwaitPairing && !ok)
    {
        lose(CameraLinkEvent::Failed);
    }
    else if (session_ == Session::Acknowledging)
    {
        if (ok)
        {
            sessionLive();
        }
        else
        {
            lose(CameraLinkEvent::Lost);
        }
    }
}

bool NanoDriver::write(const uint8_t *frame, uint16_t n, uint8_t cmdId, Frame of)
{
    return send(of, 0, cmdId, frame, n);
}

void NanoDriver::stepSession(uint32_t now)
{
    drainNotifications(now);

    if (session_ == Session::AwaitPairing && (int32_t)(now - pairingDeadline_) >= 0)
    {
        diag().noteRefusal(LinkDiag::Refusal::Unanswered, kDumlIdSetPairingPin, 0, now);
        lose(CameraLinkEvent::Lost);
    }
}

bool NanoDriver::wanted(const DumlFrame &f)
{
    if (f.cmdSet == kDumlSetCamera && (f.cmdId == kDumlIdCamStatus || isCommandAnswer(f.cmdId)))
    {
        return true;
    }
    if (f.cmdSet == kDumlSetBattery && f.cmdId == kDumlIdBattery)
    {
        return true;
    }
    if (f.cmdSet == kDumlSetPairing &&
        (f.cmdId == kDumlIdSetPairingPin || f.cmdId == kDumlIdPairingApproval))
    {
        return true;
    }
    if (f.cmdSet == kDumlSetGeneral && f.cmdId == kDumlIdParamPush)
    {
        DumlParam p;
        if (!dumlParseParam(f.payload, f.payloadLen, p))
        {
            return false;
        }
        return dumlParamNameIs(p, "cam_status") || dumlParamNameIs(p, "cam_storage");
    }
    return false;
}

void NanoDriver::drainNotifications(uint32_t now)
{
    Notifications::Record n;
    while (notif_.take(n))
    {
        DumlFrame f;
        if (dumlParse(n.data, n.len, f) == DumlParseResult::ValidFrame)
        {
            handleFrame(f, now);
        }
    }
}

void NanoDriver::handleFrame(const DumlFrame &f, uint32_t now)
{
    if (f.cmdSet == kDumlSetPairing && f.cmdId == kDumlIdSetPairingPin)
    {
        DumlPairingStatus s;
        if (!dumlPairingStatus(f.payload, f.payloadLen, s))
        {
            return;
        }
        if (s == DumlPairingStatus::AlreadyPaired)
        {
            sessionLive();
            return;
        }
        if (binding())
        {
            session_ = Session::AwaitApproval;
            return;
        }
        diag().noteRefusal(LinkDiag::Refusal::Refused, kDumlIdSetPairingPin, (uint8_t)s, now);
        lose(CameraLinkEvent::Lost);
        return;
    }

    if (f.cmdSet == kDumlSetPairing && f.cmdId == kDumlIdPairingApproval)
    {
        if (session_ != Session::AwaitApproval || dumlIsResponse(f.flags))
        {
            return;
        }
        if (!dumlPairingApproved(f.payload, f.payloadLen))
        {
            const uint8_t answer = f.payloadLen >= 1 ? f.payload[0] : 0;
            diag().noteRefusal(LinkDiag::Refusal::Refused, kDumlIdPairingApproval, answer, now);
            lose(CameraLinkEvent::Failed);
            return;
        }
        uint8_t frame[16];
        uint16_t n = 0;
        if (!dumlBuildPairingApproval(seq_++, frame, sizeof frame, n) ||
            !write(frame, n, kDumlIdPairingApproval))
        {
            lose(CameraLinkEvent::Lost);
            return;
        }
        session_ = Session::Acknowledging;
        return;
    }

    if (f.cmdSet == kDumlSetBattery && f.cmdId == kDumlIdBattery)
    {
        uint8_t pct;
        if (dumlBatteryPercent(f.payload, f.payloadLen, pct))
        {
            pushTelemetry(CameraTelemetry::Field::BatteryPercent, pct, SrcStatus);
        }
        return;
    }

    if (f.cmdSet == kDumlSetCamera && f.cmdId == kDumlIdCamStatus)
    {
        bool rec = false, fin = false;
        dumlCamStatusRecording(f.payload, f.payloadLen, rec);
        dumlCamStatusFinalising(f.payload, f.payloadLen, fin);
        pushTelemetry(CameraTelemetry::Field::Recording, (rec && !fin) ? 1u : 0u, SrcStatus);

        uint16_t secs;
        if (dumlCamStatusElapsed(f.payload, f.payloadLen, secs))
        {
            pushTelemetry(CameraTelemetry::Field::RecordingSeconds, secs, SrcStatus);
        }

        uint8_t photoState = kDumlPhotoStateIdle;
        if (dumlCamStatusPhotoState(f.payload, f.payloadLen, photoState))
        {
            if (photoState == kDumlPhotoStateSingle)
                subMode_ = DumlPhotoSubMode::Single;
            else if (photoState == kDumlPhotoStateMultiple)
                subMode_ = DumlPhotoSubMode::Burst;
        }
        const uint32_t sinceParam = now - paramPushAt_;
        if (paramPushAt_ == 0 || sinceParam >= kParamOwnsMs)
        {
            uint16_t photos = 0;
            if (dumlCamStatusRemainingPhotos(f.payload, f.payloadLen, photos))
            {
                pushTelemetry(CameraTelemetry::Field::RemainingPhotos, photos, SrcStatus);
            }
            uint16_t remainSecs = 0;
            if (dumlCamStatusRemainingVideoSeconds(f.payload, f.payloadLen, remainSecs))
            {
                pushTelemetry(CameraTelemetry::Field::RemainingVideoSeconds, remainSecs, SrcStatus);
            }
            uint8_t code = 0;
            if (dumlCamStatusMode(f.payload, f.payloadLen, code))
            {
                dial_ = code;
                pushMode(SrcStatus);
            }
        }
        return;
    }

    if (f.cmdSet == kDumlSetCamera && isCommandAnswer(f.cmdId))
    {
        if (inFlight() == CameraCommand::None)
        {
            return;
        }
        if (!dumlIsResponse(f.flags))
        {
            return;
        }
        if (f.seq != pendingSeq_)
        {
            return;
        }
        const bool isMode = f.cmdId == kDumlIdSetMode || f.cmdId == kDumlIdPhotoSubMode;
        if (isMode != (inFlight() == CameraCommand::Mode))
        {
            return;
        }
        const uint8_t status = f.payloadLen >= 1 ? f.payload[0] : 0;
        const bool ok = f.payloadLen >= 1 && status == 0;
        if (!ok)
        {
            diag().failedWrite(LinkDiag::Refusal::Refused, f.cmdId, status, now);
        }
        if (ok && f.cmdId == kDumlIdSetMode && subWanted_ != DumlPhotoSubMode::Unknown)
        {
            if (!sendSubMode(subWanted_))
            {
                settle(CameraCommandOutcome::Failed);
            }
            return;
        }
        if (ok && f.cmdId == kDumlIdPhotoSubMode)
        {
            subMode_ = subWanted_;
            pushMode(SrcStatus);
        }
        settle(ok ? CameraCommandOutcome::Acked : CameraCommandOutcome::Refused);
        return;
    }

    if (f.cmdSet == kDumlSetGeneral && f.cmdId == kDumlIdParamPush)
    {
        handleParameter(f.payload, f.payloadLen, now);
    }
}

void NanoDriver::handleParameter(const uint8_t *payload, uint16_t len, uint32_t now)
{
    paramPushAt_ = now;
    DumlParam p;
    if (!dumlParseParam(payload, len, p))
    {
        return;
    }
    if (dumlParamNameIs(p, "cam_status"))
    {
        DumlCamMode m;
        if (dumlParamCamMode(p, m))
        {
            dial_ = m.mode;
            pushMode(SrcParam);
        }
        return;
    }
    if (dumlParamNameIs(p, "cam_storage"))
    {
        DumlCamStorage s;
        if (!dumlParamCamStorage(p, s))
        {
            return;
        }
        pushTelemetry(CameraTelemetry::Field::RemainingVideoSeconds, s.videoSeconds, SrcParam);
        pushTelemetry(CameraTelemetry::Field::RemainingPhotos, s.remainingPhotos, SrcParam);
    }
}

bool NanoDriver::writeRecord(RecordDecision d)
{
    switch (d)
    {
    case RecordDecision::Start:
    case RecordDecision::Stop:
        return sendRecordFrame(d == RecordDecision::Start);
    case RecordDecision::Still:
        return sendShootPhoto();
    case RecordDecision::None:
        break;
    }
    return false;
}

bool NanoDriver::sendRecordFrame(bool on)
{
    uint8_t frame[32];
    uint16_t n = 0;
    return dumlBuildRecord(on, commandSeq(), frame, sizeof frame, n) && write(frame, n, kDumlIdRecord, Frame::Command);
}

bool NanoDriver::sendShootPhoto()
{
    uint8_t frame[32];
    uint16_t n = 0;
    return dumlBuildShootPhoto(commandSeq(), frame, sizeof frame, n) && write(frame, n, kDumlIdShootPhoto, Frame::Command);
}

void NanoDriver::pushMode(uint8_t src)
{
    if (dial_ == 0xFF)
        return;
    pushTelemetry(CameraTelemetry::Field::Mode, (uint32_t)dumlModeToCameraMode(dial_, subMode_), src);
}

void NanoDriver::resetModeState()
{
    subMode_ = DumlPhotoSubMode::Unknown;
    dial_ = 0xFF;
    subWanted_ = DumlPhotoSubMode::Unknown;
}

bool NanoDriver::sendDial(uint8_t code)
{
    uint8_t frame[32];
    uint16_t n = 0;
    return dumlBuildSetMode(code, commandSeq(), frame, sizeof frame, n) && write(frame, n, kDumlIdSetMode, Frame::Command);
}

bool NanoDriver::sendSubMode(DumlPhotoSubMode sub)
{
    uint8_t frame[32];
    uint16_t n = 0;
    return dumlBuildPhotoSubMode(sub == DumlPhotoSubMode::Burst, commandSeq(), frame, sizeof frame, n) &&
           write(frame, n, kDumlIdPhotoSubMode, Frame::Command);
}

bool NanoDriver::writeMode(CameraMode mode)
{
    bool sent = false;
    subWanted_ = DumlPhotoSubMode::Unknown;
    switch (mode)
    {
    case CameraMode::Video:
        sent = sendDial(kDumlModeVideo);
        break;
    case CameraMode::Photo:
    case CameraMode::Burst:
        subWanted_ = (mode == CameraMode::Burst) ? DumlPhotoSubMode::Burst : DumlPhotoSubMode::Single;
        sent = (dial_ == kDumlModePhoto) ? sendSubMode(subWanted_) : sendDial(kDumlModePhoto);
        break;
    case CameraMode::Other:
        break;
    }
    return sent;
}

AdvertIdentity NanoDriver::advertIdentity(const AdvertFacts &f) const
{
    return djiAdvertIdentity(f);
}

CameraReadiness NanoDriver::advertReadiness(const AdvertFacts &f) const
{
    bool awake = false;
    if (!dumlClassifyManufacturer(f.mfr, f.mfrLen) || !dumlAdvertisedAwake(f.mfr, f.mfrLen, awake))
    {
        return CameraReadiness::Unknown;
    }
    return awake ? CameraReadiness::Awake : CameraReadiness::Asleep;
}
