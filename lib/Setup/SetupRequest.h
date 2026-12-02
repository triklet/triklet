#pragma once

#include <stdint.h>
#include <string.h>

#include "CameraBond.h"
#include "ConfigDocument.h"
#include "ConfigRuntime.h"
#include "ControlCatalogue.h"
#include "SnapshotStore.h"

// The Controls tab's Save Changes: the enabled modes and the three controls.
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

// The control of an action, as controlOf() gives it for the document.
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

// The Config tab's Save Changes, one commit. The OSD preference applies at
// once, the network name at the next Setup entry, the rest at the next start.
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

// A candidate's id on the page: the address bytes in the stack's order as hex,
// a dash, the address type ("79120b38cce6-1" for E6:CC:38:0B:12:79, random).
static const uint8_t kBondIdChars = 14;
void writeBondId(const BleBond &b, char *out); // out holds kBondIdChars + 1
bool parseBondId(const char *text, BleBond &out);

// "true"/"1" or "false"/"0"; anything else refused. The decoders live here,
// not in src/, so the native suite can test them.
bool parseFormBool(const char *text, bool &out);

// Refused only when it would not fit; content is checked at commit.
bool parseSetupSsid(const char *text, char out[kSetupSsidChars + 1]);

// By controlActionName()'s spelling; an unknown name is refused.
bool parseControlAction(const char *text, ControlAction &out);

// The Cameras tab's Save Changes, per row. An omitted slot keeps the stored
// one; a slot nothing holds is refused at commit.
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
    CameraFields slots[kCameraSlots]; // slots[slot - 1]
};

// What the server sends the loop.
struct SetupRequest
{
    enum class Kind : uint8_t
    {
        None,
        SaveControls,
        DiscoveryStart, // the Pair sheet opened
        DiscoveryClose, // the sheet closed: the list is discarded
        Pair,           // the user chose `bond`
        SaveCameras,    // the Cameras tab's Save Changes
        RemoveCamera,   // Remove on `slot`'s card
        // On `action`'s card. The lease keep-alive is not a request.
        IdentifyStart,
        IdentifyCancel,
        SaveConfig,
        // Erases the stores and restarts; never passes through the runtime.
        FactoryReset,
    };

    Kind kind;
    ControlsFields controls;
    BleBond bond;
    CamerasFields cameras;
    uint8_t slot;         // RemoveCamera
    ControlAction action; // Identify*
    ConfigFields config;  // SaveConfig

    SetupRequest()
        : kind(Kind::None), controls(), bond(), cameras(), slot(0), action(ControlAction::Record),
          config()
    {
    }
};

// Why a request was refused before anything ran; never queued. A commit that
// ran answers with its CommitStatus instead.
enum class SetupRefusal : uint8_t
{
    None,
    SetFull,           // the paired set is full: refused before a scan starts
    NotServed,         // no driver in this image serves the candidate's model
    Busy,              // a bind or an update holds the substate
    NotInList,         // the choice is not in this scan's list
    NotScanning,       // the scan could not start, or is not open to choose from
    KeyStoreFull,      // no room and no unused bond to give up
    CameraFunctionOff, // off at this boot: the radio is silent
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
    }
    return "?";
}

// Carries the verdict, so the page shows the refused field without
// validating again.
struct SetupReply
{
    CommitStatus status;
    Verdict verdict;
    SetupRefusal refusal;

    SetupReply()
        : status(CommitStatus::Ok), verdict(), refusal(SetupRefusal::None) {}
    bool ok() const { return status == CommitStatus::Ok && refusal == SetupRefusal::None; }
};

// Replaces the tab's fields in the stored document and commits it through
// the runtime. On anything but Ok nothing changed.
SetupReply applySetupRequest(ConfigRuntime &rt, const SetupRequest &r);

// {"ok":true}, {"ok":false,"refused":..} or
// {"ok":false,"status":..,"field":..,"reason":..,"slot":..}; 0 if it did not
// fit.
uint16_t writeReplyJson(const SetupReply &r, char *buf, uint16_t cap);

// {"ok":<ok>}, plus "error":<error> when given: a stable code the page words.
void writeAnswerJson(bool ok, const char *error, char *buf, uint16_t cap);

// Errors a route answers before the loop sees the request. Busy here is a
// request already held open, not SetupRefusal::Busy.
enum class RouteError : uint8_t
{
    Busy,
    BadField,
    IncompleteForm,
    NotPublished,
    NoMemory,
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
    }
    return "?";
}
