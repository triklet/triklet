#pragma once

#include <stdint.h>

#include "CameraBond.h"
#include "CameraDriver.h"
#include "CameraLink.h"
#include "CameraLinkDiag.h"
#include "CameraTask.h"

// A CameraDriver whose protocol session runs on the loop over a CameraLink; the
// subclass is the family's session. A transport on the camera task drives the
// link; commands cross on the ops queue.
class CameraSession : public CameraDriver
{
public:
    typedef CameraLinkDiag LinkDiag;

    // A command unanswered for this long has failed. Never retried blind.
    static const uint32_t kCommandTimeoutMs = 2000;

    void connect(const CameraRecord &record, uint32_t, bool wakeFirst) override { open(record, false, wakeFirst); }
    void bind(const CameraRecord &record, uint32_t) override { open(record, true, false); }
    // Posted as the session's own op, link or none: an asleep camera has no
    // link to carry it.
    bool wake(const CameraRecord &record, uint32_t) override;
    void disconnect() override;
    CameraLinkState linkState() const override { return link_.state(); }
    bool takeLinkEvent(CameraLinkEvent &out) override { return link_.takeEvent(out); }
    void update(uint32_t now) override;
    bool takeTelemetry(CameraTelemetry &out) override { return link_.takeTelemetry(out); }
    bool sendRecord(RecordDecision d, uint32_t now) override;
    bool sendMode(CameraMode mode, uint32_t now) override;
    bool commandPending() const override { return link_.commandPending(); }
    bool takeCommandOutcome(CameraCommand &which, CameraCommandOutcome &out) override
    {
        return link_.takeOutcome(which, out);
    }

    // Before the camera task runs.
    virtual void begin() { link_.begin(); }
    // Where the commands go, and as which of the camera task's sessions; until
    // then none is posted.
    void attach(CameraOps &ops, uint8_t session)
    {
        ops_ = &ops;
        session_ = session;
    }
    bool holds(const CameraRecord &record) const override;

    // The transport's half of the link, and the counters both tasks tally.
    CameraLink &link() { return link_; }
    LinkDiag &diag() { return diag_; }

protected:
    CameraSession()
        : diag_(), active_(), command_() {}

    // Loop task, once a connect is accepted and before it is posted: what the
    // session hands its transport.
    virtual void offer(const CameraRecord &) {}
    // The wake broadcast's advertisement data for this camera, written into
    // `out` (kCameraFrameMax), and its length; 0, the default, for a model
    // whose wake is the connection.
    virtual uint8_t wakeAdvert(const BleBond &, uint8_t *) const { return 0; }

    // The session: begun at each Up the camera task reports (false fails the
    // attempt), ended when the link goes. It raises Connected through
    // complete() and posts frames through send().
    virtual bool beginSession(uint32_t now) = 0;
    virtual void stepSession(uint32_t now) = 0;
    virtual void endSession() = 0;
    virtual bool writeRecord(RecordDecision d) = 0;
    virtual bool writeMode(CameraMode mode) = 0;
    virtual void wrote(bool) {}                            // whether a session frame left
    uint8_t openedHow() const { return link_.opened(); }   // what the transport said at the Up
    uint8_t failedHow() { return link_.takeFailedOpen(); } // and at a failed dial, once
    // The link in hand is to be looked up again on the camera task; the session
    // starts over at its Up.
    bool rediscover() { return post(CameraOp::rediscover(link_.attempt())); }

    // Whose frame a session posts: the pending command's, or its own.
    enum class Frame : uint8_t
    {
        Session,
        Command
    };
    void complete() { link_.complete(); }
    bool binding() const { return bind_; }
    void lose(CameraLinkEvent ev);
    bool send(Frame of, uint8_t channel, uint8_t tag, const uint8_t *frame, uint16_t n);
    // Frames posted and not yet written: periodic traffic waits on them.
    bool writing() const { return unwritten_ != 0; }
    CameraCommand inFlight() const { return link_.inFlight(); }
    // Once per command; a second settle, or one with nothing in flight, is
    // ignored.
    void settle(CameraCommandOutcome o) { link_.settle(o); }
    void pushTelemetry(CameraTelemetry::Field f, uint32_t v, uint8_t source = 0) { link_.pushTelemetry(f, v, source); }

private:
    void open(const CameraRecord &record, bool bind, bool wakeFirst);
    bool post(CameraOp op);
    bool commandPosted(bool sent, uint32_t now);
    void endLink();

    CameraLink link_;
    LinkDiag diag_;
    CameraOps *ops_ = nullptr;
    uint8_t session_ = 0;
    BleBond active_;
    bool bind_ = false;
    bool running_ = false; // the session has begun on this link
    uint8_t unwritten_ = 0;
    uint32_t reportsLost_ = 0;
    uint8_t lastCommandId_ = 0; // the id an unanswered command is reported under
    CameraOp command_;          // the op the pending command's frames ride
};
