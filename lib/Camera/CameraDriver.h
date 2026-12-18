#pragma once

#include <stdint.h>

#include "CameraMode.h"
#include "CameraRecord.h"

struct AdvertFacts;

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
    Rsdk,
};

enum class CameraReadiness : uint8_t
{
    Unknown = 0,
    Awake = 1,
    Asleep = 2,
};

enum class CameraLinkState : uint8_t
{
    Idle = 0,
    Connecting = 1,
    Connected = 2,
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
    Connected = 0,
    Failed = 1,
    Lost = 2,
};

enum class CameraStorage : uint8_t
{
    Ok = 0,
    Full = 1,
    Removed = 2,
    Error = 3,
    Busy = 4,
};

struct CameraTelemetry
{
    enum class Field : uint8_t
    {
        Recording,
        RecordingSeconds,
        BatteryPercent,
        RemainingVideoSeconds,
        RemainingPhotos,
        Storage,
        Mode,
    };
    Field field;
    uint32_t value;

    uint8_t source;

    CameraTelemetry()
        : field(Field::Recording), value(0), source(0) {}
};

enum class RecordDecision : uint8_t
{
    None,
    Start,
    Stop,
    Still,
};

enum class CameraCommand : uint8_t
{
    None = 0,
    ShutterOn = 1,
    ShutterOff = 2,
    Mode = 3,
};

enum class CameraCommandOutcome : uint8_t
{
    Acked = 0,
    Refused = 1,
    Failed = 2,
};

static const uint16_t kWakeBroadcastMs = 3000;

class CameraServing
{
public:
    virtual ~CameraServing() {}
    virtual bool canServe(const CameraRecord &record) const = 0;
};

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

class CameraDriver : public CameraServing
{
public:
    virtual ~CameraDriver() {}

    virtual CameraProtocol protocol() const = 0;

    virtual CameraModel heldModel() const { return CameraModel::Unknown; }
    virtual bool heldModelUnlisted() const { return false; }

    virtual void localAddress(const uint8_t[6]) {}

    virtual AdvertIdentity advertIdentity(const AdvertFacts &) const { return AdvertIdentity(); }
    virtual CameraReadiness advertReadiness(const AdvertFacts &) const
    {
        return CameraReadiness::Unknown;
    }

    bool canServe(const CameraRecord &record) const override;

    virtual void connect(const CameraRecord &record, uint32_t now, bool wakeFirst) = 0;

    virtual void bind(const CameraRecord &record, uint32_t now) { connect(record, now, false); }

    virtual bool awaitingApproval() const { return false; }

    virtual bool wake(const CameraRecord &, uint32_t) { return false; }

    virtual void disconnect() = 0;

    virtual CameraLinkState linkState() const = 0;
    virtual bool holds(const CameraRecord &) const { return false; }
    virtual bool takeLinkEvent(CameraLinkEvent &out) = 0;

    virtual bool takeTelemetry(CameraTelemetry &out) = 0;

    virtual bool sendRecord(RecordDecision d, uint32_t now) = 0;

    virtual bool sendMode(CameraMode mode, uint32_t now) = 0;
    virtual bool commandPending() const = 0;
    virtual bool takeCommandOutcome(CameraCommand &which, CameraCommandOutcome &out) = 0;

    virtual void update(uint32_t now) = 0;
};
