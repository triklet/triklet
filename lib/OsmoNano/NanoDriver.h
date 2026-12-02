#pragma once

// The Osmo Nano's CameraDriver over DUML; the session runs on the loop.
// Unlike the GoPro, the session must be opened (the camera sends nothing until
// SetPairingPIN is answered), a sleeping camera drops the link after ~4.4 s so
// the wake goes out early, there is no keep-alive, and an undeclinable 55-66 Hz
// parameter stream is filtered by wanted() before any copy.

#include <stdint.h>

#include "CameraCrossing.h"
#include "CameraSession.h"
#include "DumlProtocol.h"

class NanoDriver : public CameraSession
{
public:
    NanoDriver();

    // The pairing identifier (0x07/0x45) is derived from the board address the
    // transport hands over once the stack is up; until then it is empty and a
    // session refuses to register.
    void localAddress(const uint8_t addr[6]) override;
    const char *pairingIdentifier() const { return identifier_; }

    // Shown by the camera while it asks for approval.
    static const char *const kPairingToken;

    CameraProtocol protocol() const override { return CameraProtocol::Duml; }
    AdvertIdentity advertIdentity(const AdvertFacts &f) const override;
    CameraReadiness advertReadiness(const AdvertFacts &f) const override;
    bool awaitingApproval() const override
    {
        return linkState() == CameraLinkState::Connected && session_ == Session::AwaitApproval;
    }
    void begin() override;

    // The largest kept frame is cam_storage's, 87 bytes.
    typedef CameraNotifications<96, 8> Notifications;
    Notifications &notifications() { return notif_; }
    // Keeps state, command answers, battery, pairing and the two parameters.
    static bool wanted(const DumlFrame &f);

    // The frame a telemetry value came from, carried in
    // CameraTelemetry::source.
    enum Source : uint8_t
    {
        SrcNone = 0,
        SrcStatus = 1, // 0x02/0x80, ~9.9 Hz, unbidden and always ours
        SrcParam = 2,  // 0x00/0x99 cam_status/cam_storage -- another client's
    };

private:
    enum class Session : uint8_t
    {
        None,
        AwaitPairing,  // SetPairingPIN sent, awaiting 0x07/0x45's answer
        AwaitApproval, // the camera is asking its owner
        Acknowledging, // the owner approved; the acknowledgement is on its way
        Live,          // registered; the parameter stream is flowing
    };

    bool beginSession(uint32_t now) override;
    void stepSession(uint32_t now) override;
    void endSession() override;
    bool writeRecord(RecordDecision d) override;
    bool writeMode(CameraMode mode) override;
    void wrote(bool ok) override;

    void drainNotifications(uint32_t now);
    void handleFrame(const DumlFrame &f, uint32_t now);
    void handleParameter(const uint8_t *payload, uint16_t len, uint32_t now);
    bool sendRecordFrame(bool on);
    bool sendShootPhoto();
    bool sendDial(uint8_t code);
    bool sendSubMode(DumlPhotoSubMode sub);
    void resetModeState();
    void pushMode(uint8_t src);
    bool write(const uint8_t *frame, uint16_t n, uint8_t cmdId, Frame of = Frame::Session); // to fff5
    // A connect completes when registration is answered, not at link up.
    void sessionLive();

    uint16_t seq_; // one per connection, echoed in responses

    char identifier_[kDumlIdentifierChars + 1];

    // Mode and capacities come from the parameter push (wider photo count)
    // while it arrives, else from the status frame. The push only flows while
    // another client holds a subscription and can stop mid-link, hence a
    // timeout rather than a flag.
    static const uint32_t kParamOwnsMs = 1000;
    uint32_t paramPushAt_; // the loop's clock at the last one; 0 = none

    // Set by our acknowledged 0x02/0xFB or a capture's photo_state; Unknown on
    // every new link.
    DumlPhotoSubMode subMode_;
    uint8_t dial_; // cam_status @57; 0xFF until reported

    // A Photo or Burst change sends the dial, then the sub-mode on its answer.
    DumlPhotoSubMode subWanted_; // Unknown for Video

    Session session_;

    // Bounds AwaitPairing only; the owner's approval wait is Pairing's.
    uint32_t pairingDeadline_;

    Notifications notif_;
};
