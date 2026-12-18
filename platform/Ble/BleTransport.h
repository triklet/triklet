#pragma once

#if defined(CB_CAMERA)

#include <stdint.h>

#include <NimBLEDevice.h>

#include "BleCentral.h"
#include "CameraSession.h"

class BleTransport : public BleSession
{
public:
    typedef CameraLinkDiag LinkDiag;

    uint8_t index() const { return index_; }

    void begin() override;
    void workerStep() override;
    void doConnect(const CameraOp &op) override;
    void doDisconnect() override;
    void doRecord(const CameraOp &op) override { transmit(op); }
    void doChangeMode(const CameraOp &op) override { transmit(op); }
    void doWrite(const CameraOp &op) override { transmit(op); }
    void doRediscover(const CameraOp &op) override;
    void doWake(const CameraOp &op) override { (void)central_.broadcast(op.frame, op.len); }
    bool dialOvertaken() const override { return driver_.link().dialOvertaken(); }

protected:
    BleTransport(BleCentral &central, CameraSession &driver);

    virtual bool subscribe() = 0;
    virtual bool writeFrame(uint8_t channel, const uint8_t *frame, uint8_t n) = 0;
    virtual void endTransport() = 0;
    virtual bool resubscribe() { return false; }

    const BleBond &bond() const { return dial_.bond; }
    uint8_t slot() const { return dial_.slot; }
    CameraLink &link() { return driver_.link(); }
    LinkDiag &diag() { return driver_.diag(); }

    BleCentral &central_;
    CameraSession &driver_;
    NimBLEClient *client_ = nullptr;
    uint8_t openedHow_ = 0;

private:
    bool openLink();
    void dropLink(CameraLinkEvent ev);
    void transmit(const CameraOp &op);

    CameraOp dial_;
    uint8_t index_;
};

#endif
