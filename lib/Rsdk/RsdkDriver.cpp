#include "RsdkDriver.h"

#include <string.h>

#include "CameraAdvert.h"
#include "CameraProfile.h"
#include "DjiAdvert.h"

namespace
{
// A camera that remembers the bridge answered in 30 ms (the probe's run 3); a
// bind's verdict is a person's, bounded by Pairing, not here.
const uint32_t kAnswerTimeoutMs = 3000;
} // namespace

RsdkDriver::RsdkDriver()
    : seq_(0), pendingSeq_(0), session_(Session::None), deadline_(0), addr_(), deviceId_(0),
      reported_(CameraModel::Unknown), unlisted_(false)
{
}

void RsdkDriver::localAddress(const uint8_t addr[6])
{
    memcpy(addr_, addr, sizeof addr_);
    deviceId_ = rsdkBridgeDeviceId(addr_);
}

void RsdkDriver::begin()
{
    CameraSession::begin();
    notif_.begin();
}

AdvertIdentity RsdkDriver::advertIdentity(const AdvertFacts &f) const
{
    return djiAdvertIdentity(f);
}

bool RsdkDriver::wanted(const RsdkFrame &f)
{
    if (f.response())
    {
        return true;
    }
    return (f.cmdSet == kRsdkSetGeneral && f.cmdId == kRsdkIdConnect) ||
           (f.cmdSet == kRsdkSetCamera && f.cmdId == kRsdkIdStatus);
}

void RsdkDriver::sessionLive()
{
    session_ = Session::Live;
    complete();
}

// Connected waits for the handshake and the subscription: a bind reporting
// success at transport-up would be recorded as paired while the camera still
// asked its owner.
bool RsdkDriver::beginSession(uint32_t now)
{
    notif_.discard();
    seq_ = 1;
    reported_ = CameraModel::Unknown;
    unlisted_ = false;
    uint8_t frame[64];
    uint16_t n = 0;
    // The number is shown beside the camera's prompt and compared by nobody here.
    const uint8_t verify = binding() ? kRsdkVerifyPrompt : kRsdkVerifyNone;
    const uint16_t code = (uint16_t)(1000 + now % 9000);
    if (deviceId_ == 0 || !rsdkBuildConnectRequest(deviceId_, addr_, verify, code, seq_++, frame, sizeof frame, n) ||
        !send(Frame::Session, 0, kRsdkIdConnect, frame, n))
    {
        return false;
    }
    session_ = Session::AwaitVerdict;
    deadline_ = now + kAnswerTimeoutMs;
    return true;
}

void RsdkDriver::endSession()
{
    session_ = Session::None;
}

void RsdkDriver::wrote(bool ok)
{
    if (ok)
    {
        return;
    }
    if (session_ == Session::AwaitVerdict)
    {
        lose(CameraLinkEvent::Failed);
    }
    else if (session_ == Session::Subscribing)
    {
        lose(CameraLinkEvent::Lost);
    }
}

void RsdkDriver::stepSession(uint32_t now)
{
    drainNotifications(now);
    // A bind's verdict waits for a person; everything else is the camera's to give promptly.
    const bool timed = (session_ == Session::AwaitVerdict && !binding()) || session_ == Session::Subscribing;
    if (timed && (int32_t)(now - deadline_) >= 0)
    {
        const uint8_t id = session_ == Session::Subscribing ? kRsdkIdSubscribe : kRsdkIdConnect;
        diag().noteRefusal(LinkDiag::Refusal::Unanswered, id, 0, now);
        lose(CameraLinkEvent::Lost);
    }
}

void RsdkDriver::drainNotifications(uint32_t now)
{
    Notifications::Record n;
    while (session_ != Session::None && notif_.take(n)) // a frame behind the one that lost the link is not read
    {
        RsdkFrame f;
        if (rsdkParse(n.data, n.len, f) == RsdkParseResult::ValidFrame)
        {
            handleFrame(f, now);
        }
    }
}

void RsdkDriver::noteCamera(uint32_t cameraId)
{
    reported_ = cameraModelReported(protocol(), cameraId);
    unlisted_ = cameraId != 0 && reported_ == CameraModel::Unknown;
}

// A camera that declined: a bind did not complete; a reconnect in RUN is a lost
// link, never a bind.
void RsdkDriver::refused(uint8_t id, uint8_t status, uint32_t now)
{
    diag().noteRefusal(LinkDiag::Refusal::Refused, id, status, now);
    lose(binding() ? CameraLinkEvent::Failed : CameraLinkEvent::Lost);
}

void RsdkDriver::handleConnect(const RsdkFrame &f, uint32_t now)
{
    uint32_t cameraId = 0;
    if (f.response())
    {
        uint8_t ret = 0;
        if (rsdkConnectReply(f.payload, f.payloadLen, cameraId, ret))
        {
            noteCamera(cameraId);
            if (ret != 0)
            {
                refused(kRsdkIdConnect, ret, now);
            }
        }
        return;
    }
    bool allowed = false;
    if (!rsdkConnectVerdict(f.payload, f.payloadLen, cameraId, allowed) || session_ != Session::AwaitVerdict)
    {
        return;
    }
    noteCamera(cameraId);
    if (!allowed)
    {
        refused(kRsdkIdConnect, 1, now);
        return;
    }
    uint8_t frame[32];
    uint16_t n = 0;
    pendingSeq_ = seq_++;
    if (!rsdkBuildConnectAck(deviceId_, f.seq, frame, sizeof frame, n) ||
        !send(Frame::Session, 0, kRsdkIdConnect, frame, n) ||
        !rsdkBuildSubscribe(pendingSeq_, frame, sizeof frame, n) || !send(Frame::Session, 0, kRsdkIdSubscribe, frame, n))
    {
        lose(CameraLinkEvent::Lost);
        return;
    }
    session_ = Session::Subscribing;
    deadline_ = now + kAnswerTimeoutMs;
}

void RsdkDriver::handleFrame(const RsdkFrame &f, uint32_t now)
{
    if (f.cmdSet == kRsdkSetGeneral && f.cmdId == kRsdkIdConnect)
    {
        handleConnect(f, now);
        return;
    }

    if (f.response() && session_ == Session::Subscribing && f.seq == pendingSeq_)
    {
        sessionLive();
        return;
    }

    if (f.cmdSet == kRsdkSetCamera && f.cmdId == kRsdkIdStatus && !f.response())
    {
        handleStatus(f);
        return;
    }

    // By sequence number: the mode switch is answered under the record id.
    if (f.response() && inFlight() != CameraCommand::None && f.seq == pendingSeq_)
    {
        const bool ok = rsdkReplyOk(f.payload, f.payloadLen);
        if (!ok)
        {
            diag().failedWrite(LinkDiag::Refusal::Refused, f.cmdId, f.payloadLen >= 1 ? f.payload[0] : 0, now);
        }
        settle(ok ? CameraCommandOutcome::Acked : CameraCommandOutcome::Refused);
    }
}

void RsdkDriver::handleStatus(const RsdkFrame &f)
{
    RsdkStatus s;
    if (!rsdkParseStatus(f.payload, f.payloadLen, s))
    {
        return;
    }
    // Asleep with the link kept: a lost link, as a held Nano's is.
    if (s.powerMode == kRsdkPowerAsleep)
    {
        lose(CameraLinkEvent::Lost);
        return;
    }
    pushTelemetry(CameraTelemetry::Field::Mode, (uint32_t)rsdkModeToCameraMode(s.mode));
    // "Shooting" also follows a still for ~3 s, so in Photo it is not a recording.
    const bool recording = s.status == kRsdkStatusShooting && s.mode != kRsdkModePhoto;
    pushTelemetry(CameraTelemetry::Field::Recording, recording ? 1u : 0u);
    pushTelemetry(CameraTelemetry::Field::RecordingSeconds, s.recordSeconds);
    pushTelemetry(CameraTelemetry::Field::RemainingPhotos, s.remainingPhotos);
    pushTelemetry(CameraTelemetry::Field::RemainingVideoSeconds, s.remainingSeconds);
    if (s.battery <= 100)
    {
        pushTelemetry(CameraTelemetry::Field::BatteryPercent, s.battery);
    }
}

// A still is the camera's own Record key, chosen from the mode CameraActions decided on.
bool RsdkDriver::writeRecord(RecordDecision d)
{
    uint8_t frame[32];
    uint16_t n = 0;
    pendingSeq_ = seq_++;
    switch (d)
    {
    case RecordDecision::Start:
    case RecordDecision::Stop:
        return rsdkBuildRecord(d == RecordDecision::Start, pendingSeq_, frame, sizeof frame, n) &&
               send(Frame::Command, 0, kRsdkIdRecord, frame, n);
    case RecordDecision::Still:
        return rsdkBuildKeyPress(kRsdkKeyRecord, pendingSeq_, frame, sizeof frame, n) &&
               send(Frame::Command, 0, kRsdkIdKeyReport, frame, n);
    case RecordDecision::None:
        break;
    }
    return false;
}

bool RsdkDriver::writeMode(CameraMode mode)
{
    uint8_t frame[32];
    uint16_t n = 0;
    pendingSeq_ = seq_++;
    return rsdkBuildSetMode(mode, pendingSeq_, frame, sizeof frame, n) &&
           send(Frame::Command, 0, kRsdkIdSetMode, frame, n);
}
