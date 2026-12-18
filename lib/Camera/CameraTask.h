#pragma once

#include <stdint.h>

#include "CameraBond.h"
#include "CameraDriver.h"
#include "CameraCrossing.h"

static const uint8_t kCameraFrameMax = 56;

struct CameraOp
{
    enum class Kind : uint8_t
    {
        Connect,
        Disconnect,
        Record,
        ChangeMode,
        Write,
        Rediscover,
        Wake
    };

    Kind kind;
    uint8_t session;
    uint8_t attempt;
    uint8_t slot;
    RecordDecision decision;
    CameraMode mode;
    BleBond bond;
    uint8_t channel;
    uint8_t tag;
    uint8_t len;
    uint8_t frame[kCameraFrameMax];

    static CameraOp connect(const BleBond &bond, uint8_t attempt, uint8_t slot)
    {
        CameraOp op{};
        op.kind = Kind::Connect;
        op.bond = bond;
        op.attempt = attempt;
        op.slot = slot;
        return op;
    }

    static CameraOp disconnect()
    {
        CameraOp op{};
        op.kind = Kind::Disconnect;
        return op;
    }

    static CameraOp record(RecordDecision d)
    {
        CameraOp op{};
        op.kind = Kind::Record;
        op.decision = d;
        return op;
    }

    static CameraOp changeMode(CameraMode m)
    {
        CameraOp op{};
        op.kind = Kind::ChangeMode;
        op.mode = m;
        return op;
    }

    static CameraOp write()
    {
        CameraOp op{};
        op.kind = Kind::Write;
        return op;
    }

    static CameraOp rediscover(uint8_t attempt)
    {
        CameraOp op{};
        op.kind = Kind::Rediscover;
        op.attempt = attempt;
        return op;
    }

    static CameraOp wake()
    {
        CameraOp op{};
        op.kind = Kind::Wake;
        return op;
    }
};

static const size_t kCameraOpDepth = 8;
using CameraOps = CameraQueue<CameraOp, kCameraOpDepth>;

inline CameraCommand commandOf(const CameraOp &op)
{
    if (op.kind == CameraOp::Kind::ChangeMode)
    {
        return CameraCommand::Mode;
    }
    if (op.kind != CameraOp::Kind::Record)
    {
        return CameraCommand::None;
    }
    switch (op.decision)
    {
    case RecordDecision::Start:
    case RecordDecision::Still:
        return CameraCommand::ShutterOn;
    case RecordDecision::Stop:
        return CameraCommand::ShutterOff;
    case RecordDecision::None:
        break;
    }
    return CameraCommand::None;
}

class BleSession
{
public:
    virtual ~BleSession() {}

    virtual void begin() {}

    virtual void workerStep() = 0;
    virtual void doConnect(const CameraOp &op) = 0;
    virtual void doDisconnect() = 0;
    virtual void doRecord(const CameraOp &) {}
    virtual void doChangeMode(const CameraOp &) {}
    virtual void doWrite(const CameraOp &) {}
    virtual void doRediscover(const CameraOp &) {}
    virtual void doWake(const CameraOp &) {}

    virtual bool dialOvertaken() const = 0;
};

inline void cameraTaskTurn(CameraOps &ops, BleSession *const *sessions, uint8_t count, uint32_t waitTicks)
{
    CameraOp op;
    if (ops.receive(op, waitTicks) && op.session < count)
    {
        BleSession &s = *sessions[op.session];
        switch (op.kind)
        {
        case CameraOp::Kind::Connect:
            s.doConnect(op);
            break;
        case CameraOp::Kind::Disconnect:
            s.doDisconnect();
            break;
        case CameraOp::Kind::Record:
            s.doRecord(op);
            break;
        case CameraOp::Kind::ChangeMode:
            s.doChangeMode(op);
            break;
        case CameraOp::Kind::Write:
            s.doWrite(op);
            break;
        case CameraOp::Kind::Rediscover:
            s.doRediscover(op);
            break;
        case CameraOp::Kind::Wake:
            s.doWake(op);
            break;
        }
    }
    for (uint8_t i = 0; i < count; i++)
    {
        sessions[i]->workerStep();
    }
}
