#pragma once

#include <stdint.h>

#include "CameraBond.h"
#include "CameraDriver.h"
#include "CameraLink.h"
#include "CameraLinkDiag.h"
#include "CameraTask.h"

class CameraSession : public CameraDriver
{
public:
    typedef CameraLinkDiag LinkDiag;

    static const uint32_t kCommandTimeoutMs = 2000;

    void connect(const CameraRecord &record, uint32_t, bool wakeFirst) override { open(record, false, wakeFirst); }
    void bind(const CameraRecord &record, uint32_t) override { open(record, true, false); }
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

    virtual void begin() { link_.begin(); }
    void attach(CameraOps &ops, uint8_t session)
    {
        ops_ = &ops;
        session_ = session;
    }
    bool holds(const CameraRecord &record) const override;

    CameraLink &link() { return link_; }
    LinkDiag &diag() { return diag_; }

protected:
    CameraSession()
        : diag_(), active_(), command_() {}

    virtual void offer(const CameraRecord &) {}
    virtual uint8_t wakeAdvert(const BleBond &, uint8_t *) const { return 0; }

    virtual bool beginSession(uint32_t now) = 0;
    virtual void stepSession(uint32_t now) = 0;
    virtual void endSession() = 0;
    virtual bool writeRecord(RecordDecision d) = 0;
    virtual bool writeMode(CameraMode mode) = 0;
    virtual void wrote(bool) {}
    uint8_t openedHow() const { return link_.opened(); }
    uint8_t failedHow() { return link_.takeFailedOpen(); }
    bool rediscover() { return post(CameraOp::rediscover(link_.attempt())); }

    enum class Frame : uint8_t
    {
        Session,
        Command
    };
    void complete() { link_.complete(); }
    bool binding() const { return bind_; }
    void lose(CameraLinkEvent ev);
    bool send(Frame of, uint8_t channel, uint8_t tag, const uint8_t *frame, uint16_t n);
    bool writing() const { return unwritten_ != 0; }
    CameraCommand inFlight() const { return link_.inFlight(); }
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
    bool running_ = false;
    uint8_t unwritten_ = 0;
    uint32_t reportsLost_ = 0;
    uint8_t lastCommandId_ = 0;
    CameraOp command_;
};
