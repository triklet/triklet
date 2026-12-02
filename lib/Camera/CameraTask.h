#pragma once

#include <stdint.h>

#include "CameraBond.h"
#include "CameraDriver.h"
#include "CameraCrossing.h"

// The largest frame a session sends: the Action 6's connection request, 51 bytes; the Nano's pairing
// registration is 45.
static const uint8_t kCameraFrameMax = 56;

// A command the loop hands the camera task, which runs one blocking Bluetooth
// operation per command and then reports.
struct CameraOp
{
    enum class Kind : uint8_t
    {
        Connect, // a wake broadcast first when it carries one
        Disconnect,
        Record,     // the frames of a record command
        ChangeMode, // the frames of a mode command
        Write,      // the session's own traffic
        Rediscover, // look the held link's characteristics up again and resubscribe
        Wake        // the camera's wake broadcast, its advertisement data in the frame
    };

    Kind kind;
    uint8_t session;
    uint8_t attempt;
    uint8_t slot;            // the camera's pairing slot
    RecordDecision decision; // Record: the loop's, spelt by the driver
    CameraMode mode;         // ChangeMode
    BleBond bond;
    uint8_t channel; // a frame's characteristic, in the driver's numbering
    uint8_t tag;     // a frame's protocol id, for the reports and the diagnostics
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

// The command an op answers for; None for connect, disconnect, the session's writes and a wake.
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

// A driver's link, as the camera task drives it; the protocol session runs on the loop.
class BleSession
{
public:
    virtual ~BleSession() {}

    // Loop task, from BleCentral::begin(), before the camera task runs.
    virtual void begin() {}

    // Camera task. Everything that can block on the radio is done here.
    virtual void workerStep() = 0;
    virtual void doConnect(const CameraOp &op) = 0;
    virtual void doDisconnect() = 0;
    // Empty only for the camera-task suites' stubs, which take no writes.
    virtual void doRecord(const CameraOp &) {}
    virtual void doChangeMode(const CameraOp &) {}
    virtual void doWrite(const CameraOp &) {}
    // Look the held link up again, for a driver that opened it on stored handles.
    virtual void doRediscover(const CameraOp &) {}
    // Hand a wake broadcast to the radio; it needs no link.
    virtual void doWake(const CameraOp &) {}

    // Either task. True once the dial this session last asked for was overtaken by its own disconnect().
    virtual bool dialOvertaken() const = 0;
};

// One turn of the camera task: at most one command, then every session's step,
// so a write goes out before the step that reports on it.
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
