#pragma once

// The R-SDK CameraDriver (Osmo Action 6): the protocol session on the loop
// task. Opened by a connection request, the camera's verdict, then a
// subscription. A push saying the camera is asleep reads as a lost link.

#include <stdint.h>

#include "CameraCrossing.h"
#include "CameraSession.h"
#include "RsdkProtocol.h"

class RsdkDriver : public CameraSession
{
public:
    RsdkDriver();

    // The identity the camera remembers; no session opens until it is in.
    void localAddress(const uint8_t addr[6]) override;
    uint32_t deviceId() const { return deviceId_; }

    CameraProtocol protocol() const override { return CameraProtocol::Rsdk; }
    CameraModel heldModel() const override { return reported_; }
    bool heldModelUnlisted() const override { return unlisted_; }
    AdvertIdentity advertIdentity(const AdvertFacts &f) const override;
    // A bind waits on the camera owner's verdict.
    bool awaitingApproval() const override
    {
        return binding() && linkState() == CameraLinkState::Connected && session_ == Session::AwaitVerdict;
    }
    void begin() override;

    // The largest kept frame is the 56-byte status push.
    typedef CameraNotifications<64, 8> Notifications;
    Notifications &notifications() { return notif_; }
    static bool wanted(const RsdkFrame &f);

private:
    enum class Session : uint8_t
    {
        None,
        AwaitVerdict, // the connection request is out; the camera's own request carries the verdict
        Subscribing,  // allowed, acknowledged; the subscription's reply makes the session live
        Live,
    };

    bool beginSession(uint32_t now) override;
    void stepSession(uint32_t now) override;
    void endSession() override;
    uint8_t wakeAdvert(const BleBond &camera, uint8_t *out) const override
    {
        return rsdkWakeAdvert(camera.addr, out);
    }
    bool writeRecord(RecordDecision d) override;
    bool writeMode(CameraMode mode) override;
    void wrote(bool ok) override;

    void drainNotifications(uint32_t now);
    void handleFrame(const RsdkFrame &f, uint32_t now);
    void handleConnect(const RsdkFrame &f, uint32_t now);
    void handleStatus(const RsdkFrame &f);
    void noteCamera(uint32_t cameraId);
    void refused(uint8_t id, uint8_t status, uint32_t now);
    void sessionLive();

    uint16_t seq_;
    uint16_t pendingSeq_; // the subscription's sequence number while Subscribing, the command's once Live
    Session session_;
    uint32_t deadline_;
    uint8_t addr_[6];
    uint32_t deviceId_; // zero until the address is in
    CameraModel reported_;
    bool unlisted_;
    Notifications notif_;
};
