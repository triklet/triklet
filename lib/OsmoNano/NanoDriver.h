#pragma once

#include <stdint.h>

#include "CameraCrossing.h"
#include "CameraSession.h"
#include "DumlProtocol.h"

class NanoDriver : public CameraSession
{
public:
    NanoDriver();

    void localAddress(const uint8_t addr[6]) override;
    const char *pairingIdentifier() const { return identifier_; }

    static const char *const kPairingToken;

    CameraProtocol protocol() const override { return CameraProtocol::Duml; }
    AdvertIdentity advertIdentity(const AdvertFacts &f) const override;
    CameraReadiness advertReadiness(const AdvertFacts &f) const override;
    bool awaitingApproval() const override
    {
        return linkState() == CameraLinkState::Connected && session_ == Session::AwaitApproval;
    }
    void begin() override;

    typedef CameraNotifications<96, 8> Notifications;
    Notifications &notifications() { return notif_; }
    static bool wanted(const DumlFrame &f);

    enum Source : uint8_t
    {
        SrcNone = 0,
        SrcStatus = 1,
        SrcParam = 2,
    };

private:
    enum class Session : uint8_t
    {
        None,
        AwaitPairing,
        AwaitApproval,
        Acknowledging,
        Live,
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
    bool write(const uint8_t *frame, uint16_t n, uint8_t cmdId, Frame of = Frame::Session);
    uint16_t commandSeq() { return pendingSeq_ = seq_++; }
    void sessionLive();

    uint16_t seq_;
    uint16_t pendingSeq_;

    char identifier_[kDumlIdentifierChars + 1];

    static const uint32_t kParamOwnsMs = 1000;
    uint32_t paramPushAt_;

    DumlPhotoSubMode subMode_;
    uint8_t dial_;

    DumlPhotoSubMode subWanted_;

    Session session_;

    uint32_t pairingDeadline_;

    Notifications notif_;
};
