#pragma once

#include <stdint.h>

#include "CameraMode.h"
#include "CameraRecord.h"

// Declared, not included: CameraAdvert.h needs CameraBond.h, which includes
// this header.
struct AdvertFacts;

// The generic camera the rest of the bridge sees; above it only the registry
// asks a driver its protocol. Data, not transport, so it compiles natively. A
// driver only reports what the camera said; the confirmed truth is
// CameraTruth's.

// The namespace an advertised model id is read in. Not a protocol: DJI's model
// byte names cameras that speak DUML and cameras that do not.
enum class CameraMaker : uint8_t
{
    None,
    GoPro,
    Dji,
};

enum class CameraProtocol : uint8_t
{
    None,
    OpenGoPro,
    Duml,
    Rsdk, // DJI's R-SDK, the Osmo Action 6's
};

// What the advertisement says about being awake. Unknown ranks as awake; only
// Asleep ranks below.
enum class CameraReadiness : uint8_t
{
    Unknown = 0,
    Awake = 1,
    Asleep = 2,
};

// The state is polled; the ends are events taken once, so a connect that fails
// before the caller looks again is still seen.
enum class CameraLinkState : uint8_t
{
    Idle = 0,       // not trying to hold any camera
    Connecting = 1, // a directed connect is in flight
    Connected = 2,  // holding the camera
};

inline const char *cameraLinkStateName(CameraLinkState s)
{
    switch (s)
    {
    case CameraLinkState::Idle:
        return "Idle";
    case CameraLinkState::Connecting:
        return "Connecting";
    case CameraLinkState::Connected:
        return "Connected";
    }
    return "?";
}

enum class CameraLinkEvent : uint8_t
{
    Connected = 0, // the last connect() completed
    Failed = 1,    // the last connect() did not complete
    Lost = 2,      // a held connection dropped
};

// Full raises CARD FULL; Removed and Error raise CAM ERR.
enum class CameraStorage : uint8_t
{
    Ok = 0,
    Full = 1,
    Removed = 2,
    Error = 3,
    Busy = 4,
};

// One reported field, taken once. A field never reported stays invalid, not
// estimated.
struct CameraTelemetry
{
    enum class Field : uint8_t
    {
        Recording,             // value 0/1
        RecordingSeconds,      // elapsed, while recording
        BatteryPercent,        // 0..100
        RemainingVideoSeconds, // capacity in the video modes
        RemainingPhotos,       // capacity in the photo modes
        Storage,               // a CameraStorage
        Mode,                  // a CameraMode
    };
    Field field;
    uint32_t value;

    // Which driver source reported it (opaque, 0 for one source). Rides with
    // the value because the Nano sends the same fields in two frames at
    // different rates.
    uint8_t source;

    CameraTelemetry()
        : field(Field::Recording), value(0), source(0) {}
};

// What a Record edge means against the confirmed mode and recording. Burst's
// Record is Still.
enum class RecordDecision : uint8_t
{
    None,  // unavailable, a command pending, the mode unknown, or a mode the
           // bridge does not operate (CameraMode::Other): the press is lost
    Start, // video, camera says not recording
    Stop,  // video, camera says recording
    Still, // Photo or Burst: one shutter press
};

// One command outstanding at a time. Start and Still are both ShutterOn; only
// the frame differs.
enum class CameraCommand : uint8_t
{
    None = 0,
    ShutterOn = 1, // start recording, or one still
    ShutterOff = 2,
    Mode = 3,
};

enum class CameraCommandOutcome : uint8_t
{
    Acked = 0,   // the camera acknowledged it: delivered (REC STOP's anchor)
    Refused = 1, // the camera understood and declined
    Failed = 2,  // never acknowledged: the link dropped, or it timed out
};

// One wake broadcast's length; at most one is on the air at a time.
static const uint16_t kWakeBroadcastMs = 3000;

// A driver answers for itself, the registry for every driver in the image.
class CameraServing
{
public:
    virtual ~CameraServing() {}
    virtual bool canServe(const CameraRecord &record) const = 0;
};

// A recognised camera with no model row is shown by its maker's name.
struct AdvertIdentity
{
    CameraMaker maker;
    CameraModel model;

    AdvertIdentity()
        : maker(CameraMaker::None), model(CameraModel::Unknown) {}
    AdvertIdentity(CameraMaker by, CameraModel m)
        : maker(by), model(m) {}

    bool recognised() const { return maker != CameraMaker::None; }
};

// Implemented per camera family (GoProDriver over BLE; a fake in the native
// suites). now is ms.
class CameraDriver : public CameraServing
{
public:
    virtual ~CameraDriver() {}

    // What CameraDrivers registers it by; answers with no camera present.
    virtual CameraProtocol protocol() const = 0;

    // The model the held camera reported, which overrides its advertisement;
    // Unknown until said.
    virtual CameraModel heldModel() const { return CameraModel::Unknown; }
    // The camera named a model with no row: a bind to it is refused.
    virtual bool heldModelUnlisted() const { return false; }

    // The board's address, for a family whose camera is told who is asking.
    virtual void localAddress(const uint8_t[6]) {}

    // Read with the family's own codec; Unknown readiness where the
    // advertisement has no awake bit.
    virtual AdvertIdentity advertIdentity(const AdvertFacts &) const { return AdvertIdentity(); }
    virtual CameraReadiness advertReadiness(const AdvertFacts &) const
    {
        return CameraReadiness::Unknown;
    }

    // Selection must not offer a record the driver would refuse, or the same
    // one would be chosen every pass. Default: every model of the driver's
    // protocol.
    bool canServe(const CameraRecord &record) const override;

    // A directed connect to a paired camera by its bond, never a scan. The
    // outcome arrives as an event; called while not Idle it fails. `wakeFirst`:
    // send the model's wake before the dial.
    virtual void connect(const CameraRecord &record, uint32_t now, bool wakeFirst) = 0;

    // A connect in Setup with the owner present: the only place a driver may
    // wait for the camera's approval, so a bridge never registers itself just
    // by being in range.
    virtual void bind(const CameraRecord &record, uint32_t now) { connect(record, now, /*wakeFirst=*/false); }

    // The camera is asking its owner to approve on its own screen; the
    // directed-bind bound is not spent meanwhile.
    virtual bool awaitingApproval() const { return false; }

    // The wake round's broadcast, kWakeBroadcastMs beside the scan, with no
    // connect after it. True when handed over; the default (a model woken by
    // the connect) sends nothing.
    virtual bool wake(const CameraRecord &, uint32_t) { return false; }

    // Sends the camera nothing (a recording keeps running). Idempotent; raises
    // no event.
    virtual void disconnect() = 0;

    virtual CameraLinkState linkState() const = 0;
    virtual bool holds(const CameraRecord &) const { return false; }
    virtual bool takeLinkEvent(CameraLinkEvent &out) = 0;

    // In arrival order.
    virtual bool takeTelemetry(CameraTelemetry &out) = 0;

    // The decision, not a shutter boolean: the Nano's still is its own command
    // (0x02/0x01) and its record control is refused in Photo. None must be
    // answered false (-Werror=switch). False when refused here; true means an
    // outcome will follow.
    virtual bool sendRecord(RecordDecision d, uint32_t now) = 0;

    virtual bool sendMode(CameraMode mode, uint32_t now) = 0;
    virtual bool commandPending() const = 0;
    virtual bool takeCommandOutcome(CameraCommand &which, CameraCommandOutcome &out) = 0;

    // Services the stack and the connect state machine. Every loop pass.
    virtual void update(uint32_t now) = 0;
};
