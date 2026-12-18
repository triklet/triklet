#pragma once

#include <stdint.h>

#include "CameraCrossing.h"
#include "CameraDetails.h"
#include "CameraSession.h"
#include "GoProProtocol.h"
#include "StoredHandles.h"

class GoProDriver : public CameraSession
{
public:
    GoProDriver();

    CameraProtocol protocol() const override { return CameraProtocol::OpenGoPro; }
    CameraModel heldModel() const override { return reported_; }
    bool heldModelUnlisted() const override { return unlisted_; }
    AdvertIdentity advertIdentity(const AdvertFacts &f) const override;
    CameraReadiness advertReadiness(const AdvertFacts &f) const override;
    void update(uint32_t now) override;
    bool sendMode(CameraMode mode, uint32_t now) override;
    void begin() override;

    enum Handle : uint8_t
    {
        Command,
        Settings,
        Query,
        CommandRsp,
        QueryRsp,
        CommandCccd,
        QueryCccd,
        kHandleCount
    };
    static_assert(kHandleCount <= CameraDetails::kHandles, "the details hold every Handle");
    static const uint8_t kRequests = Query + 1;

    typedef CameraNotifications<20, 32> Notifications;
    Notifications &notifications() { return notif_; }
    CameraCell<CameraDetails> &offered() { return offered_; }
    struct Learned
    {
        uint8_t slot;
        CameraDetails details;
    };
    CameraQueue<Learned, 2> &learned() { return learned_; }

private:
    enum class Session : uint8_t
    {
        None,
        AwaitReady,
        Registering,
        Live,
    };

    void offer(const CameraRecord &record) override;
    bool beginSession(uint32_t now) override;
    void stepSession(uint32_t now) override;
    void endSession() override;
    bool writeRecord(RecordDecision d) override;
    bool writeMode(CameraMode mode) override;
    void wrote(bool ok) override;

    void drainNotifications(uint32_t now);
    void handleCommandResponse(const uint8_t *payload, uint16_t len, uint32_t now);
    void handleQueryResponse(const uint8_t *payload, uint16_t len, uint32_t now);
    static void statusSink(void *ctx, uint8_t id, const uint8_t *value, uint8_t len);
    void askPresets(uint32_t now);
    bool presetFor(CameraMode mode, uint32_t &id) const;
    bool burstReachable() const;
    void resetModeState();
    bool write(Handle which, const uint8_t *frame, uint8_t n, Frame of = Frame::Session);
    void sendHardwareInfo(uint32_t now);

    Session session_;
    uint32_t nextKeepAliveAt_;
    uint32_t nextStatusPollAt_;
    uint32_t readyRetryAt_;
    uint32_t sessionDeadline_;
    StoredHandles trust_;

    CameraCell<CameraDetails> offered_;
    CameraQueue<Learned, 2> learned_;

    GoProPhotoPresets presets_;
    bool presetsAnswered_;
    CameraModel reported_;
    bool unlisted_;
    uint32_t nextPresetAskAt_;

    CameraMode modeWanted_;
    bool subModeSent_;

    GoProCommandReassembler cmdRx_;
    GoProReassembler queryRx_;

    Notifications notif_;
};
