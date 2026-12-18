#include "BleTransport.h"

#if defined(CB_CAMERA)

#include <Arduino.h>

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
    if (!link().current(op.attempt))
    {
        return;
    }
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
        if (client_ != nullptr)
        {
            diag().lastErr = client_->getLastError();
        }
        return false;
    }
    return !dialOvertaken() && subscribe();
}

void BleTransport::doDisconnect()
{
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

void BleTransport::transmit(const CameraOp &op)
{
    if (!link().held() || !link().current(op.attempt))
    {
        return;
    }
    diag().writes++;
    const uint32_t at = millis();
    const bool ok = writeFrame(op.channel, op.frame, op.len);
    if (!ok)
    {
        diag().failedWrite(LinkDiag::Refusal::Transport, op.tag, 0, at);
    }
    link().wrote(commandOf(op), ok, at);
}

#endif
