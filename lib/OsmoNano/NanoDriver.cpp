#include "NanoDriver.h"

#include <string.h>

#include "CameraAdvert.h"
#include "DjiAdvert.h"

namespace
{
// A directed connect gives up quickly so a camera that does not answer costs a
// bounded attempt; ActiveCamera's reconnect backoff spaces the retries.

// How long the camera has to answer SetPairingPIN before the connect is called
// failed. The bench run was answered in 0.37 s; 2 s is well inside the ~4.4 s
// a SLEEPING camera holds the link, so a wake that did not take shows as a
// dropped link, not a driver waiting on an answer that cannot come.
const uint32_t kPairingTimeoutMs = 2000;

// The Nano is heard by BleCentral's passive scan (58 advertisements in 30 s,
// local name only), so nothing here needs an active one.

// The cmdIds this driver SENDS, the only ones that can answer a command it is
// waiting on. wanted() and handleFrame() both ask it: widening one and not the
// other reads on a bench as a camera that ignores the command.
bool isCommandAnswer(uint8_t cmdId)
{
    return cmdId == kDumlIdRecord || cmdId == kDumlIdShootPhoto || cmdId == kDumlIdSetMode ||
           cmdId == kDumlIdPhotoSubMode;
}
} // namespace

const char *const NanoDriver::kPairingToken = "osmo";

void NanoDriver::localAddress(const uint8_t addr[6])
{
    // A failure would need a shorter buffer. An unwritten buffer stays empty
    // and the bind refuses rather than registering this bridge as "".
    dumlBridgeIdentifier(addr, identifier_, (uint8_t)sizeof identifier_);
}

NanoDriver::NanoDriver()
    : seq_(0), identifier_(), paramPushAt_(0),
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
    // Where a connect COMPLETES, by either road: the camera knew this
    // identifier or its owner has just approved it. Raised once per connection.
    session_ = Session::Live;
    complete();
}

// Once the camera task reports the link up. Connected is raised by
// sessionLive(), not here: a bind reporting success at transport-up would be
// recorded as paired while the camera still asked its owner. The
// three frames are posted together; a refused one fails the attempt in wrote().
bool NanoDriver::beginSession(uint32_t now)
{
    notif_.discard(); // an old AlreadyPaired would complete a bind
    seq_ = 1;
    uint8_t frame[64];
    uint16_t n = 0;

    if (!dumlBuildSessionOpen(seq_++, frame, sizeof frame, n) || !write(frame, n, kDumlIdSessionOpen))
    {
        return false;
    }
    // The wake goes out SECOND, ahead of the registration it does not depend
    // on: a sleeping camera closes the link at ~4.4 s whatever traffic flows
    // and this frame stops that clock. Unconditional: the passive availability
    // scan does not carry the sleep byte. Sending it to an ALREADY AWAKE camera
    // is the untested case. The answer is not read; the filter drops it.
    if (!dumlBuildWake(seq_++, frame, sizeof frame, n) || !write(frame, n, kDumlIdWake))
    {
        return false;
    }
    // The registration is what opens the stream: a connected, subscribed Nano
    // that skips it receives nothing at all.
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

// Whichever way the link ended, the session starts again from nothing.
void NanoDriver::endSession()
{
    session_ = Session::None;
    paramPushAt_ = 0;
    resetModeState();
}

// Whether each posted frame left. The state says which: only the three opening
// frames before the answer, only the acknowledgement after the approval.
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

    // No keep-alive. What IS timed is the registration, AwaitPairing only: a
    // camera that never answers it will never carry anything. An approval is
    // NOT bounded here; what is waited for is a person, and the 30 s wait for
    // the owner's approval belongs to the bind.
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
        return true; // state and timer at ~9 Hz, and the command answers
    }
    if (f.cmdSet == kDumlSetBattery && f.cmdId == kDumlIdBattery)
    {
        return true;
    }
    if (f.cmdSet == kDumlSetPairing &&
        (f.cmdId == kDumlIdSetPairingPin || f.cmdId == kDumlIdPairingApproval))
    {
        // 0x46 is the owner's approval of a bind: a REQUEST the camera raises
        // when its owner presses approve, not a reply. An allowlist of only
        // what we asked for would drop it here and the bind would wait out its
        // 30 s.
        return true;
    }
    if (f.cmdSet == kDumlSetGeneral && f.cmdId == kDumlIdParamPush)
    {
        // The firehose. Two of roughly twenty members are read, separated only
        // by name, so it is checked HERE rather than after a copy (up to a
        // hundred bytes, fifty-five times a second).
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
        // Re-parsed, not queued as a DumlFrame: its payload is a POINTER into
        // the host task's stack buffer.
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
        // APPROVAL REQUIRED: the camera prompts its OWNER, and the answer
        // (0x07/0x46) completes a pairing THE CAMERA REMEMBERS.
        // A bind and a reconnect are two cases; only a bind (binding()) ever
        // waits for approval.
        if (binding())
        {
            // A BIND, in Setup, owner present: wait. Nothing is sent or decided
            // here; Pairing owns the 30 s wait. A session state, not a flag,
            // so the registration deadline simply does not apply.
            session_ = Session::AwaitApproval;
            return;
        }
        // A RECONNECT, in RUN: nobody is at the camera, and a bridge must not
        // register itself because it happened to be in range. A lost link, not
        // a bind. Lost, not Failed: Connected was already
        // raised, and ActiveCamera retries the same camera; the owner may be
        // about to approve.
        diag().noteRefusal(LinkDiag::Refusal::Refused, kDumlIdSetPairingPin, (uint8_t)s, now);
        lose(CameraLinkEvent::Lost);
        return;
    }

    // The approval arrives as a REQUEST. Acknowledging it with response flags
    // completes the registration and writes something the camera keeps, so it
    // is sent ONLY for an approval actually given, during a bind. The session
    // is live once wrote() hears it left.
    if (f.cmdSet == kDumlSetPairing && f.cmdId == kDumlIdPairingApproval)
    {
        if (session_ != Session::AwaitApproval || dumlIsResponse(f.flags))
        {
            return; // nothing is being waited for, or this is an answer
        }
        // A refusal is noted by the camera task; noting it here too would
        // report one failed write twice.
        uint8_t frame[16]; // the frame is kDumlOverhead + 1 = 14 bytes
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
        // 0xC1 (finalising) has the recording bit SET but the elapsed counter
        // already cleared; reporting recording puts REC against a zero timer.
        pushTelemetry(CameraTelemetry::Field::Recording, (rec && !fin) ? 1u : 0u, SrcStatus);

        uint16_t secs;
        if (dumlCamStatusElapsed(f.payload, f.payloadLen, secs))
        {
            pushTelemetry(CameraTelemetry::Field::RecordingSeconds, secs, SrcStatus);
        }

        // A capture says which sub-mode the body is in, whoever set it (1
        // single, 2 burst), so a body set to burst by hand reads Burst
        // from its first capture on.
        uint8_t photoState = kDumlPhotoStateIdle;
        if (dumlCamStatusPhotoState(f.payload, f.payloadLen, photoState))
        {
            if (photoState == kDumlPhotoStateSingle)
                subMode_ = DumlPhotoSubMode::Single;
            else if (photoState == kDumlPhotoStateMultiple)
                subMode_ = DumlPhotoSubMode::Burst;
        }
        // The mode and both capacities are in this frame too, and taken from
        // here (offsets, anchors and bounds: DumlProtocol.h's 0x02/0x80 block).
        // Without it every OSD element field would be blank on hardware.
        //
        // Skipped while the parameter push is LIVE: it is wider, so a u16 must
        // not land on its u32 nine times a second. Live is a freshness window,
        // not a flag: the stream is another client's, and when it stops these
        // fields come straight back here.
        //
        // Both capacities are delivered as reported, INCLUDING the zero in the
        // unit that does not belong to the current mode. That is
        // camera-confirmed state and stops a stale figure outliving a
        // mode change; CameraTruth never renders the zero.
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
                // dumlModeToCameraMode is the ONE mapping, shared with the
                // parameter path, so the two cannot read the camera
                // differently. An unnamed code reports Other, not a guess.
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
        // The RESPONSE bit is load-bearing: the answer ids are the ids we sent,
        // so a camera REQUEST on the same cmdSet/cmdId would close a command
        // nothing had answered. Every captured acknowledgement, four of them,
        // was `flags c0`.
        if (!dumlIsResponse(f.flags))
        {
            return;
        }
        // One boolean, deliberately: 0x02/0x01 and 0x02/0x02 both answer a
        // shutter press, 0x02/0xE1 a mode. The id must match the outstanding
        // COMMAND, not the frame that went out.
        const bool isMode = f.cmdId == kDumlIdSetMode || f.cmdId == kDumlIdPhotoSubMode;
        if (isMode != (inFlight() == CameraCommand::Mode))
        {
            return; // an answer to something other than what is outstanding
        }
        // Payload byte 0 is the status, 0 success: four acknowledged writes
        // across two runs, all `flags c0, payload 00`. The non-zero vocabulary
        // is NOT established on this camera, so everything else is Refused with
        // its byte kept, not split into Protocol on a hunch.
        const uint8_t status = f.payloadLen >= 1 ? f.payload[0] : 0;
        const bool ok = f.payloadLen >= 1 && status == 0;
        if (!ok)
        {
            diag().failedWrite(LinkDiag::Refusal::Refused, f.cmdId, status, now);
        }
        // The Photo dial is in; the sub-mode's answer, not this one, is
        // the command's outcome.
        if (ok && f.cmdId == kDumlIdSetMode && subWanted_ != DumlPhotoSubMode::Unknown)
        {
            if (!sendSubMode(subWanted_))
            {
                settle(CameraCommandOutcome::Failed);
            }
            return;
        }
        // The sub-mode's acknowledgement IS its confirmation: there is
        // no readback, and the body's screen agreed with the `00` both ways.
        // Pushed at once so the OSD need not wait for the next status frame.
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

// UNREACHABLE on this firmware, kept deliberately. Subscribe Param is answered
// `e0`, so `wanted()` admits a stream that does not arrive. It stays because
// the camera has sent it before (242 frames in 4.4 s) and it is the WIDER
// reading: cam_storage's photo count is a u32, the status frame's a u16.
//
// The FIRST thing this does is claim the three fields for kParamOwnsMs: the
// status frame arrives at 9.9 Hz and above 65535 photos would silently replace
// the u32 with a wrapped u16. The claim EXPIRES because the stream is another
// client's and has gone away once already.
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
        // The camera's own store, never the dock's (DumlProtocol decodes only
        // the camera's pair). cameraFreeMib is decoded and NOT delivered:
        // CameraTelemetry has minutes and a count, no free-space
        // field.
        pushTelemetry(CameraTelemetry::Field::RemainingVideoSeconds, s.videoSeconds, SrcParam);
        pushTelemetry(CameraTelemetry::Field::RemainingPhotos, s.remainingPhotos, SrcParam);
    }
}

// This driver is what the interface's shape is for: the record control
// (0x02/0x02) is REFUSED in Photo with status `df` (five replies, no photo), so
// a still is its own frame, 0x02/0x01, chosen from the mode CameraActions
// decided on and never re-read.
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
    return dumlBuildRecord(on, seq_++, frame, sizeof frame, n) && write(frame, n, kDumlIdRecord, Frame::Command);
}

bool NanoDriver::sendShootPhoto()
{
    uint8_t frame[32];
    uint16_t n = 0;
    return dumlBuildShootPhoto(seq_++, frame, sizeof frame, n) && write(frame, n, kDumlIdShootPhoto, Frame::Command);
}

// The mode as the bridge names it, from the dial and the sub-mode this
// connection knows (dumlModeToCameraMode). Nothing is pushed before the camera
// has reported a dial code.
void NanoDriver::pushMode(uint8_t src)
{
    if (dial_ == 0xFF)
        return;
    pushTelemetry(CameraTelemetry::Field::Mode, (uint32_t)dumlModeToCameraMode(dial_, subMode_), src);
}

// Every link starts knowing nothing of the camera's mode.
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
    return dumlBuildSetMode(code, seq_++, frame, sizeof frame, n) && write(frame, n, kDumlIdSetMode, Frame::Command);
}

bool NanoDriver::sendSubMode(DumlPhotoSubMode sub)
{
    uint8_t frame[32];
    uint16_t n = 0;
    return dumlBuildPhotoSubMode(sub == DumlPhotoSubMode::Burst, seq_++, frame, sizeof frame, n) &&
           write(frame, n, kDumlIdPhotoSubMode, Frame::Command);
}

// Video is its dial code. Photo and Burst are the Photo dial code, then the
// sub-mode, because PHOTO MEANS SINGLE: a Photo press after a
// Burst must take one still, and the dial code alone leaves the sub-mode. The
// dial code is sent only when the camera is not already on it; 0x02/0xFB was
// measured with the body in Photo, 0x02/0xE1 [05] only from Video.
//
// `subWanted_` is the sub-mode this command still owes, Unknown for Video; the
// Photo dial's acknowledgement sends it and its own settles the command.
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

// The company id and model byte AND the service, both only in the
// scan response. The rule is DJI's, so every DJI driver gives the
// same answer and the registry's order decides nothing (djiAdvertIdentity).
AdvertIdentity NanoDriver::advertIdentity(const AdvertFacts &f) const
{
    return djiAdvertIdentity(f);
}

// Read only from a field classified as the Nano's: its bit would be a GoPro address byte.
CameraReadiness NanoDriver::advertReadiness(const AdvertFacts &f) const
{
    bool awake = false;
    if (!dumlClassifyManufacturer(f.mfr, f.mfrLen) || !dumlAdvertisedAwake(f.mfr, f.mfrLen, awake))
    {
        return CameraReadiness::Unknown;
    }
    return awake ? CameraReadiness::Awake : CameraReadiness::Asleep;
}
