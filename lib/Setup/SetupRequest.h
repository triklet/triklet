#pragma once

#include <stdint.h>
#include <string.h>

#include "CameraBond.h"
#include "ConfigDocument.h"
#include "ConfigRuntime.h"
#include "ControlCatalogue.h"
#include "SnapshotStore.h"

struct ControlsFields
{
    uint16_t enabledModes;
    ControlConfig record;
    ControlConfig mode;
    ControlConfig switchCamera;

    ControlsFields()
        : enabledModes(0), record(), mode(), switchCamera() {}

    static ControlsFields of(const BridgeConfig &b);
    void applyTo(BridgeConfig &b) const;
};

inline const ControlConfig &controlOf(const ControlsFields &f, ControlAction a)
{
    switch (a)
    {
    case ControlAction::Mode:
        return f.mode;
    case ControlAction::SwitchCamera:
        return f.switchCamera;
    case ControlAction::Record:
        break;
    }
    return f.record;
}

inline ControlConfig &controlOf(ControlsFields &f, ControlAction a)
{
    return const_cast<ControlConfig &>(controlOf(static_cast<const ControlsFields &>(f), a));
}

inline ControlsFields ControlsFields::of(const BridgeConfig &b)
{
    ControlsFields c;
    c.enabledModes = b.enabledModes;
    for (uint8_t i = 0; i < kControlActions; i++)
        controlOf(c, (ControlAction)i) = controlOf(b, (ControlAction)i);
    return c;
}

inline void ControlsFields::applyTo(BridgeConfig &b) const
{
    b.enabledModes = enabledModes;
    for (uint8_t i = 0; i < kControlActions; i++)
        controlOf(b, (ControlAction)i) = controlOf(*this, (ControlAction)i);
}

struct ConfigFields
{
    bool osdSend;
    bool cameraFunction;
    bool lazyStart;
    char setupSsid[kSetupSsidChars + 1];

    ConfigFields()
        : osdSend(true), cameraFunction(true), lazyStart(false), setupSsid() {}

    static ConfigFields of(const BridgeConfig &b)
    {
        ConfigFields c;
        c.osdSend = b.osdSend;
        c.cameraFunction = b.cameraFunction;
        c.lazyStart = b.lazyStart;
        memcpy(c.setupSsid, b.setupSsid, sizeof c.setupSsid);
        return c;
    }

    void applyTo(BridgeConfig &b) const
    {
        b.osdSend = osdSend;
        b.cameraFunction = cameraFunction;
        b.lazyStart = lazyStart;
        memcpy(b.setupSsid, setupSsid, sizeof b.setupSsid);
    }
};

static const uint8_t kBondIdChars = 14;
void writeBondId(const BleBond &b, char *out);
bool parseBondId(const char *text, BleBond &out);

bool parseFormBool(const char *text, bool &out);

bool parseSetupSsid(const char *text, char out[kSetupSsidChars + 1]);

bool parseControlAction(const char *text, ControlAction &out);

struct CameraFields
{
    bool present;
    char cameraName[kCameraNameChars + 1];
    char osdName[kCameraOsdNameChars + 1];
    uint8_t priorityRank;

    CameraFields()
        : present(false), cameraName(), osdName(), priorityRank(0) {}
};

struct CamerasFields
{
    CameraFields slots[kCameraSlots];
};

struct SetupRequest
{
    enum class Kind : uint8_t
    {
        None,
        SaveControls,
        DiscoveryStart,
        DiscoveryClose,
        Pair,
        SaveCameras,
        RemoveCamera,
        IdentifyStart,
        IdentifyCancel,
        SaveConfig,
        FactoryReset,
    };

    Kind kind;
    ControlsFields controls;
    BleBond bond;
    CamerasFields cameras;
    uint8_t slot;
    ControlAction action;
    ConfigFields config;

    SetupRequest()
        : kind(Kind::None), controls(), bond(), cameras(), slot(0), action(ControlAction::Record),
          config()
    {
    }
};

enum class SetupRefusal : uint8_t
{
    None,
    SetFull,
    NotServed,
    Busy,
    NotInList,
    NotScanning,
    KeyStoreFull,
    CameraFunctionOff,
    SetUnread,
};

inline const char *setupRefusalName(SetupRefusal r)
{
    switch (r)
    {
    case SetupRefusal::None:
        return "None";
    case SetupRefusal::SetFull:
        return "SetFull";
    case SetupRefusal::NotServed:
        return "NotServed";
    case SetupRefusal::Busy:
        return "Busy";
    case SetupRefusal::NotInList:
        return "NotInList";
    case SetupRefusal::NotScanning:
        return "NotScanning";
    case SetupRefusal::KeyStoreFull:
        return "KeyStoreFull";
    case SetupRefusal::CameraFunctionOff:
        return "CameraFunctionOff";
    case SetupRefusal::SetUnread:
        return "SetUnread";
    }
    return "?";
}

struct SetupReply
{
    CommitStatus status;
    Verdict verdict;
    SetupRefusal refusal;

    SetupReply()
        : status(CommitStatus::Ok), verdict(), refusal(SetupRefusal::None) {}
    bool ok() const { return status == CommitStatus::Ok && refusal == SetupRefusal::None; }
};

SetupReply applySetupRequest(ConfigRuntime &rt, const SetupRequest &r);

uint16_t writeReplyJson(const SetupReply &r, char *buf, uint16_t cap);

void writeAnswerJson(bool ok, const char *error, char *buf, uint16_t cap);

enum class RouteError : uint8_t
{
    Busy,
    BadField,
    IncompleteForm,
    NotPublished,
    NoMemory,
    Stopped,
};

inline const char *routeErrorName(RouteError e)
{
    switch (e)
    {
    case RouteError::Busy:
        return "Busy";
    case RouteError::BadField:
        return "BadField";
    case RouteError::IncompleteForm:
        return "IncompleteForm";
    case RouteError::NotPublished:
        return "NotPublished";
    case RouteError::NoMemory:
        return "NoMemory";
    case RouteError::Stopped:
        return "Stopped";
    }
    return "?";
}
