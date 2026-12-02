#pragma once

#include <stdint.h>

#include "CameraProfile.h"
#include "CameraSet.h"
#include "RangeEvaluator.h"

// The in-memory shape of both documents. Pairing is stored apart from
// configuration so it survives the loss of every configuration snapshot.

// Authoritative for membership. The bond is opaque here and never leaves the
// device.
struct PairRecord
{
    uint8_t slot; // 1..kCameraSlots; 0 free
    CameraModel model;
    uint8_t bond[kCameraBondBytes];
    uint8_t bondLen;

    PairRecord()
        : slot(0), model(CameraModel::Unknown), bond(), bondLen(0) {}

    bool used() const { return slot != 0; }
};

struct PairSet
{
    PairRecord records[kCameraSlots];
};

enum class ControlKind : uint8_t
{
    Trigger,  // one range: outside -> inside is a press
    Switch,   // one range: Enter on entering, Leave on leaving
    Selector, // one boundary with hysteresis, a region either side
};

// The spelling the page's JSON and its form use.
inline const char *controlKindName(ControlKind k)
{
    switch (k)
    {
    case ControlKind::Trigger:
        return "Trigger";
    case ControlKind::Switch:
        return "Switch";
    case ControlKind::Selector:
        return "Selector";
    }
    return "?";
}

enum class ControlAction : uint8_t
{
    Record,
    Mode,
    SwitchCamera,
};

static const uint8_t kControlActions = 3;

// The keys of the snapshot's "controls" object and the Controls form's
// prefixes.
const char *controlActionName(ControlAction a);

// A Switch drives Record only, a Selector Mode only, a Trigger any action.
bool kindPermittedFor(ControlKind kind, ControlAction action);

// The top half of the axis, so a new control's range is one Save accepts once
// a channel is picked. A three-position switch rests on its low edge, so the
// middle reads as whichever side it was reached from.
static const Range kDefaultControlRange = {1500, RangeEvaluator::kAxisMaxUs};

// Trigger and Switch read `range`; a Selector reads its boundaries and
// `cycleLow`. The unused half is kept as stored, so re-ticking a mode loses
// nothing.
struct ControlConfig
{
    ControlKind kind;
    uint8_t aux; // 1-based AUX channel, 0 Unassigned
    Range range;
    uint16_t boundaryUs;  // a Selector's lower boundary, or its only one
    bool cycleLow;        // Video, Photo, Burst from the low end; false reverses
    uint16_t boundary2Us; // a Selector's upper boundary, three regions only

    ControlConfig()
        : kind(ControlKind::Trigger), aux(0), range(kDefaultControlRange), boundaryUs(0), cycleLow(true),
          boundary2Us(0) {}

    bool assigned() const { return aux != 0; }
};

static const uint8_t kSetupSsidChars = 32;

struct BridgeConfig
{
    uint16_t enabledModes; // the global pilot modes, a mask of cameraModeBit()
    ControlConfig record;
    ControlConfig mode;
    ControlConfig switchCamera;
    bool osdSend; // the OSD send preference
    char setupSsid[kSetupSsidChars + 1];
    // Both read once at boot. Off, cameraFunction stops all scanning, pairing
    // and commands; lazyStart leaves a sleeping camera asleep until a Record
    // press.
    bool cameraFunction;
    bool lazyStart;

    BridgeConfig()
        : enabledModes(0), record(), mode(), switchCamera(), osdSend(true), setupSsid(),
          cameraFunction(true), lazyStart(false) {}
};

struct CameraConfig
{
    uint8_t slot;
    char cameraName[kCameraNameChars + 1];
    char osdName[kCameraOsdNameChars + 1];
    uint8_t priorityRank; // 1 highest, contiguous across used slots

    CameraConfig()
        : slot(0), cameraName(), osdName(), priorityRank(0) {}

    bool used() const { return slot != 0; }
};

struct ConfigDocument
{
    BridgeConfig bridge;
    CameraConfig cameras[kCameraSlots];
};

// Video, Photo and Burst; Other is a reported mode only, so its bit is refused.
static const uint16_t kEnableableModes = kCameraCanonicalModeMask;

// A newer schema is refused. Configuration schemas 1 and 2 are not migrated
// and load Reset; the paired set is unaffected.
static const uint16_t kPairSchema = 1;
static const uint16_t kConfigSchema = 3;
