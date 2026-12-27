#pragma once

#include <stdint.h>

#include "CameraDriver.h"
#include "CameraTask.h"
#include "CameraCrossing.h"

class CameraLink
{
public:
    static const size_t kReports = kCameraOpDepth + 1 + 2;

    void begin();

    CameraLinkState state() const { return state_; }
    uint8_t attempt() const { return attempt_; }
    void connecting() { state_ = CameraLinkState::Connecting; }
    void connectNotSent();
    void raise(CameraLinkEvent ev);
    void disconnect();
    void complete();
    void lose(CameraLinkEvent ev);

    bool startCommand(CameraCommand c);
    void commandNotSent();
    bool commandPending() const { return pending_ != CameraCommand::None; }
    CameraCommand inFlight() const { return pending_; }
    void sent(CameraCommand c, uint32_t at);
    bool overdue(uint32_t now, uint32_t timeoutMs) const;
    void settle(CameraCommandOutcome o);

    template <typename OnWrite>
    void pump(OnWrite onWrite);
    void pump()
    {
        pump([](bool) {});
    }
    bool takeUp();
    uint8_t opened() const { return opened_; }
    uint8_t takeFailedOpen();
    bool takeEvent(CameraLinkEvent &out);
    bool takeOutcome(CameraCommand &which, CameraCommandOutcome &out);
    bool takeTelemetry(CameraTelemetry &out) { return telemetry_.receive(out, 0); }
    void pushTelemetry(CameraTelemetry::Field f, uint32_t v, uint8_t source);

    bool current(uint8_t attempt) const;
    void dial(uint8_t attempt) { linkAttempt_ = attempt; }
    bool dialOvertaken() const { return !current(linkAttempt_); }
    bool held() const { return held_; }
    bool adopt(uint8_t opened = 0);
    void resubscribed(uint8_t opened = 0);
    void dialFailed(uint8_t opened = 0)
    {
        report(Report::Kind::Event, CameraLinkEvent::Failed, CameraCommand::None, false, 0, opened);
    }
    void drop(CameraLinkEvent ev);
    void release() { held_ = false; }
    void wrote(CameraCommand which, bool ok, uint32_t at);

    uint32_t reportsLost() const { return reports_.dropped(); }

private:
    struct Report
    {
        enum class Kind : uint8_t
        {
            Up,
            Event,
            Wrote
        };
        uint8_t attempt;
        Kind kind;
        CameraLinkEvent event;
        CameraCommand which;
        bool ok;
        uint8_t opened;
        uint32_t at;
    };

    void report(Report::Kind kind, CameraLinkEvent ev, CameraCommand which = CameraCommand::None, bool ok = false,
                uint32_t at = 0, uint8_t opened = 0);
    void apply(const Report &r);
    void idle();

    CameraLinkState state_ = CameraLinkState::Idle;
    uint8_t attempt_ = 0;
    bool ready_ = false;
    bool up_ = false;
    uint8_t opened_ = 0;
    uint8_t failedOpen_ = 0;
    CameraCommand pending_ = CameraCommand::None;
    CameraCommand written_ = CameraCommand::None;
    uint32_t sentAt_ = 0;
    bool eventPending_ = false;
    CameraLinkEvent event_ = CameraLinkEvent::Failed;
    CameraCommand outcomeCmd_ = CameraCommand::None;
    CameraCommandOutcome outcome_ = CameraCommandOutcome::Failed;

    bool held_ = false;
    uint8_t linkAttempt_ = 0;

    CameraCell<uint8_t> attempts_;
    CameraQueue<Report, kReports> reports_;
    CameraQueue<CameraTelemetry, 16> telemetry_;
};

inline void CameraLink::begin()
{
    attempts_.begin();
    attempts_.publish(attempt_);
    reports_.begin();
    telemetry_.begin();
}

inline void CameraLink::connectNotSent()
{
    idle();
    raise(CameraLinkEvent::Failed);
}

inline void CameraLink::idle()
{
    state_ = CameraLinkState::Idle;
    ready_ = false;
    up_ = false;
    telemetry_.discard();
}

inline void CameraLink::raise(CameraLinkEvent ev)
{
    eventPending_ = true;
    event_ = ev;
}

inline void CameraLink::disconnect()
{
    attempt_++;
    attempts_.publish(attempt_);
    idle();
    pending_ = CameraCommand::None;
    written_ = CameraCommand::None;
}

inline void CameraLink::complete()
{
    ready_ = true;
    state_ = CameraLinkState::Connected;
    raise(CameraLinkEvent::Connected);
}

inline void CameraLink::lose(CameraLinkEvent ev)
{
    settle(CameraCommandOutcome::Failed);
    disconnect();
    raise(ev);
}

inline bool CameraLink::startCommand(CameraCommand c)
{
    if (!ready_ || pending_ != CameraCommand::None)
    {
        return false;
    }
    pending_ = c;
    return true;
}

inline void CameraLink::commandNotSent()
{
    settle(CameraCommandOutcome::Failed);
}

inline void CameraLink::sent(CameraCommand c, uint32_t at)
{
    written_ = c;
    sentAt_ = at;
}

inline bool CameraLink::overdue(uint32_t now, uint32_t timeoutMs) const
{
    return written_ != CameraCommand::None && (int32_t)(now - sentAt_) >= (int32_t)timeoutMs;
}

inline void CameraLink::settle(CameraCommandOutcome o)
{
    if (pending_ == CameraCommand::None)
    {
        return;
    }
    outcomeCmd_ = pending_;
    outcome_ = o;
    pending_ = CameraCommand::None;
    written_ = CameraCommand::None;
}

template <typename OnWrite>
void CameraLink::pump(OnWrite onWrite)
{
    Report r;
    while (reports_.receive(r, 0))
    {
        if (r.attempt != attempt_)
        {
            continue;
        }
        apply(r);
        if (r.kind == Report::Kind::Wrote)
        {
            onWrite(r.ok);
        }
    }
}

inline void CameraLink::apply(const Report &r)
{
    switch (r.kind)
    {
    case Report::Kind::Up:
        state_ = CameraLinkState::Connected;
        up_ = true;
        opened_ = r.opened;
        break;
    case Report::Kind::Event:
        settle(CameraCommandOutcome::Failed);
        idle();
        failedOpen_ = r.opened;
        raise(r.event);
        break;
    case Report::Kind::Wrote:
        if (r.which == CameraCommand::None || r.which != pending_)
        {
            break;
        }
        if (!r.ok)
        {
            settle(CameraCommandOutcome::Failed);
        }
        else if (written_ == CameraCommand::None)
        {
            sent(r.which, r.at);
        }
        break;
    }
}

inline bool CameraLink::takeUp()
{
    const bool up = up_;
    up_ = false;
    return up;
}

inline uint8_t CameraLink::takeFailedOpen()
{
    const uint8_t how = failedOpen_;
    failedOpen_ = 0;
    return how;
}

inline bool CameraLink::takeEvent(CameraLinkEvent &out)
{
    if (!eventPending_)
    {
        return false;
    }
    out = event_;
    eventPending_ = false;
    return true;
}

inline bool CameraLink::takeOutcome(CameraCommand &which, CameraCommandOutcome &out)
{
    if (outcomeCmd_ == CameraCommand::None)
    {
        return false;
    }
    which = outcomeCmd_;
    out = outcome_;
    outcomeCmd_ = CameraCommand::None;
    return true;
}

inline bool CameraLink::current(uint8_t attempt) const
{
    uint8_t now = attempt;
    (void)attempts_.read(now);
    return now == attempt;
}

inline bool CameraLink::adopt(uint8_t opened)
{
    if (dialOvertaken())
    {
        return false;
    }
    held_ = true;
    report(Report::Kind::Up, CameraLinkEvent::Connected, CameraCommand::None, false, 0, opened);
    return true;
}

inline void CameraLink::drop(CameraLinkEvent ev)
{
    held_ = false;
    report(Report::Kind::Event, ev);
}

inline void CameraLink::resubscribed(uint8_t opened)
{
    if (held_)
    {
        report(Report::Kind::Up, CameraLinkEvent::Connected, CameraCommand::None, false, 0, opened);
    }
}

inline void CameraLink::wrote(CameraCommand which, bool ok, uint32_t at)
{
    report(Report::Kind::Wrote, CameraLinkEvent::Failed, which, ok, at);
}

inline void CameraLink::pushTelemetry(CameraTelemetry::Field f, uint32_t v, uint8_t source)
{
    CameraTelemetry t;
    t.field = f;
    t.value = v;
    t.source = source;
    (void)telemetry_.send(t);
}

inline void CameraLink::report(Report::Kind kind, CameraLinkEvent ev, CameraCommand which, bool ok, uint32_t at,
                               uint8_t opened)
{
    (void)reports_.send(Report{linkAttempt_, kind, ev, which, ok, opened, at});
}
