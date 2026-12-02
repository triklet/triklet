#include "BleTransport.h"

#if defined(CB_CAMERA)

#include <Arduino.h> // millis(): NimBLE 2.x does not bring it in

BleTransport::BleTransport(BleCentral &central, CameraSession &driver)
    : central_(central), driver_(driver), dial_(), index_(central.attach(*this))
{
}

void BleTransport::begin()
{
    uint8_t addr[6];
    central_.localAddress(addr);
    driver_.localAddress(addr);
    driver_.begin();
}

void BleTransport::doConnect(const CameraOp &op)
{
    // An attempt disconnect() has overtaken is nobody's: before the dial it is
    // not made, after it the link is taken down and nothing is said.
    if (!link().current(op.attempt))
    {
        return;
    }
    // Beside the dial, which the camera answers once it is awake and advertising.
    if (op.len != 0)
    {
        doWake(op);
    }
    dial_ = op;
    link().dial(op.attempt);
    openedHow_ = 0;
    if (!openLink())
    {
        link().dialFailed(openedHow_);
        doDisconnect();
        return;
    }
    // Up is the transport alone; Connected waits for the session on the loop.
    if (!link().adopt(openedHow_))
    {
        doDisconnect();
        return;
    }
    central_.resumeScan();
}

bool BleTransport::openLink()
{
    diag().attempts++;
    if (!central_.connect(dial_.bond, client_, *this))
    {
        diag().linkFailed++;
        diag().lastErr = client_->getLastError();
        return false;
    }
    // Overtaken while dialling: back out before the session's setup is spent on it.
    return !dialOvertaken() && subscribe();
}

void BleTransport::doDisconnect()
{
    // Send the camera nothing: a recording there keeps running.
    central_.release(*this);
    link().release();
    endTransport();
}

void BleTransport::dropLink(CameraLinkEvent ev)
{
    if (ev == CameraLinkEvent::Lost)
    {
        diag().lost++;
    }
    doDisconnect();
    link().drop(ev);
}

void BleTransport::workerStep()
{
    if (!link().held())
    {
        return;
    }
    if (client_ == nullptr || !client_->isConnected())
    {
        dropLink(CameraLinkEvent::Lost);
    }
}

void BleTransport::doRediscover(const CameraOp &op)
{
    if (!link().held() || !link().current(op.attempt))
    {
        return;
    }
    openedHow_ = 0;
    if (!resubscribe())
    {
        dropLink(CameraLinkEvent::Lost);
        return;
    }
    link().resubscribed(openedHow_);
}

// A frame for a link the loop has since left, or one this task has dropped, is not written.
void BleTransport::transmit(const CameraOp &op)
{
    if (!link().held() || !link().current(op.attempt))
    {
        return;
    }
    diag().writes++;
    const uint32_t at = millis(); // before the write, so the camera's response time counts against the timeout
    const bool ok = writeFrame(op.channel, op.frame, op.len);
    if (!ok)
    {
        diag().failedWrite(LinkDiag::Refusal::Transport, op.tag, 0, at);
    }
    link().wrote(commandOf(op), ok, at);
}

#endif // CB_CAMERA
