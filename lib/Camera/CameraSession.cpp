#include "CameraSession.h"

#include <string.h>

bool CameraSession::post(CameraOp op)
{
    if (ops_ == nullptr)
    {
        return false;
    }
    op.session = session_;
    return ops_->send(op);
}

bool CameraSession::holds(const CameraRecord &record) const
{
    BleBond b;
    return link_.state() == CameraLinkState::Connected && BleBond::unpack(record, b) && b == active_;
}

void CameraSession::open(const CameraRecord &record, bool bind, bool wakeFirst)
{
    BleBond b;
    // The family guard is the last word, whatever asked; Failed, so a caller still gets an event.
    if (link_.state() != CameraLinkState::Idle || !canServe(record) || !BleBond::unpack(record, b))
    {
        link_.raise(CameraLinkEvent::Failed);
        return;
    }
    active_ = b;
    bind_ = bind;
    offer(record);
    // Connecting is published here, so the next pass does not post a second connect.
    link_.connecting();
    CameraOp op = CameraOp::connect(b, link_.attempt(), record.slot);
    if (wakeFirst)
    {
        op.len = wakeAdvert(b, op.frame); // none for a model whose wake is the connection
    }
    if (!post(op))
    {
        link_.connectNotSent();
    }
}

bool CameraSession::wake(const CameraRecord &record, uint32_t)
{
    BleBond b;
    if (!canServe(record) || !BleBond::unpack(record, b))
    {
        return false;
    }
    CameraOp op = CameraOp::wake();
    op.len = wakeAdvert(b, op.frame);
    return op.len != 0 && post(op);
}

void CameraSession::disconnect()
{
    // Idle here, so the caller can select another camera in the same pass. A dial in the air for the
    // camera being left is given up at the end of the pass (BleCentral::abandonOvertakenDial, on a
    // Switch Camera).
    link_.disconnect();
    endLink();
    (void)post(CameraOp::disconnect());
}

// The session gave the link up: a timeout, or a camera that will not carry it.
void CameraSession::lose(CameraLinkEvent ev)
{
    if (ev == CameraLinkEvent::Lost)
    {
        diag_.lost++;
    }
    link_.lose(ev);
    endLink();
    (void)post(CameraOp::disconnect());
}

void CameraSession::endLink()
{
    unwritten_ = 0; // what the camera task still holds for this link, it drops
    if (running_)
    {
        running_ = false;
        endSession();
    }
}

void CameraSession::update(uint32_t now)
{
    link_.pump([this](bool ok) {
        unwritten_--;
        wrote(ok);
    });
    // The queue has room for every report the ops can draw, so a lost one means the count is wrong
    // somewhere: give the link up and reconnect.
    const uint32_t lost = link_.reportsLost();
    if (lost != reportsLost_)
    {
        reportsLost_ = lost;
        if (link_.state() != CameraLinkState::Idle)
        {
            lose(CameraLinkEvent::Lost);
        }
    }
    if (link_.state() == CameraLinkState::Idle)
    {
        endLink();
        return;
    }
    if (link_.takeUp())
    {
        if (running_)
        {
            endSession(); // up again, by a discovery: from nothing
        }
        running_ = true;
        if (!beginSession(now))
        {
            lose(CameraLinkEvent::Failed);
            return;
        }
    }
    if (!running_)
    {
        return;
    }
    stepSession(now);
    // Never answered: failed, and never retried blind.
    if (link_.overdue(now, kCommandTimeoutMs))
    {
        diag_.failedWrite(LinkDiag::Refusal::Unanswered, lastCommandId_, 0, now);
        link_.settle(CameraCommandOutcome::Failed);
    }
}

bool CameraSession::send(Frame of, uint8_t channel, uint8_t tag, const uint8_t *frame, uint16_t n)
{
    if (n == 0 || n > kCameraFrameMax)
    {
        return false;
    }
    CameraOp op = of == Frame::Command ? command_ : CameraOp::write();
    op.attempt = link_.attempt();
    op.channel = channel;
    op.tag = tag;
    op.len = (uint8_t)n;
    memcpy(op.frame, frame, n);
    if (of == Frame::Command)
    {
        lastCommandId_ = tag;
    }
    if (!post(op))
    {
        return false;
    }
    unwritten_++;
    return true;
}

bool CameraSession::commandPosted(bool sent, uint32_t now)
{
    if (!sent)
    {
        // Never left the bridge: neither the camera's failure nor the link's.
        diag_.failedWrite(LinkDiag::Refusal::NotSent, 0, 0, now);
        link_.commandNotSent();
    }
    return sent;
}

bool CameraSession::sendRecord(RecordDecision d, uint32_t now)
{
    command_ = CameraOp::record(d);
    const CameraCommand c = commandOf(command_);
    return c != CameraCommand::None && link_.startCommand(c) && commandPosted(writeRecord(d), now);
}

bool CameraSession::sendMode(CameraMode mode, uint32_t now)
{
    // Other is every mode the bridge does not name, so no command means "go there".
    // No default: -Wswitch makes the next mode decide here.
    switch (mode)
    {
    case CameraMode::Video:
    case CameraMode::Photo:
    case CameraMode::Burst:
        command_ = CameraOp::changeMode(mode);
        return link_.startCommand(CameraCommand::Mode) && commandPosted(writeMode(mode), now);
    case CameraMode::Other:
        break;
    }
    return false;
}
