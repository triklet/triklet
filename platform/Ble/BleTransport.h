#pragma once

// A session's link on the camera task, reported to the loop through its
// CameraLink; subclasses supply the family's GATT.

#if defined(CB_CAMERA)

#include <stdint.h>

#include <NimBLEDevice.h>

#include "BleCentral.h"
#include "CameraSession.h"

class BleTransport : public BleSession
{
public:
    typedef CameraLinkDiag LinkDiag;

    // kNoSession when the central refused the attach.
    uint8_t index() const { return index_; }

    void begin() override;
    // Blocking NimBLE calls stay on the camera task: a 5 s connect on the loop
    // task would outlast the MSP silence that declares the FC lost.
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
    // The central must not have begun.
    BleTransport(BleCentral &central, CameraSession &driver);

    // A false subscribe() fails the attempt.
    virtual bool subscribe() = 0;
    virtual bool writeFrame(uint8_t channel, const uint8_t *frame, uint8_t n) = 0;
    virtual void endTransport() = 0;
    virtual bool resubscribe() { return false; } // a rediscovery, on the link in hand

    const BleBond &bond() const { return dial_.bond; }
    uint8_t slot() const { return dial_.slot; }
    CameraLink &link() { return driver_.link(); }
    // Unsynchronised counters.
    LinkDiag &diag() { return driver_.diag(); }

    BleCentral &central_;
    CameraSession &driver_;
    NimBLEClient *client_ = nullptr; // the central's, from central_.connect(); valid while held
    uint8_t openedHow_ = 0;          // set by subscribe()/resubscribe(), carried by the Up or failure

private:
    bool openLink();
    void dropLink(CameraLinkEvent ev);
    void transmit(const CameraOp &op);

    CameraOp dial_; // camera task: the connect in hand
    uint8_t index_;
};

#endif // CB_CAMERA
