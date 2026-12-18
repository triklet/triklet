#pragma once

#include <stdint.h>

#include "CameraProfile.h"
#include "CameraSet.h"
#include "RangeEvaluator.h"

struct PairRecord
{
    uint8_t slot;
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
    Trigger,
    Switch,
    Selector,
};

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

const char *controlActionName(ControlAction a);

bool kindPermittedFor(ControlKind kind, ControlAction action);

static const Range kDefaultControlRange = {1500, RangeEvaluator::kAxisMaxUs};

struct ControlConfig
{
    ControlKind kind;
    uint8_t aux;
    Range range;
    uint16_t boundaryUs;
    bool cycleLow;
    uint16_t boundary2Us;

    ControlConfig()
        : kind(ControlKind::Trigger), aux(0), range(kDefaultControlRange), boundaryUs(0), cycleLow(true),
          boundary2Us(0) {}

    bool assigned() const { return aux != 0; }
};

static const uint8_t kSetupSsidChars = 32;

struct BridgeConfig
{
    uint16_t enabledModes;
    ControlConfig record;
    ControlConfig mode;
    ControlConfig switchCamera;
    bool osdSend;
    char setupSsid[kSetupSsidChars + 1];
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
    uint8_t priorityRank;

    CameraConfig()
        : slot(0), cameraName(), osdName(), priorityRank(0) {}

    bool used() const { return slot != 0; }
};

struct ConfigDocument
{
    BridgeConfig bridge;
    CameraConfig cameras[kCameraSlots];
};

static const uint16_t kEnableableModes = kCameraCanonicalModeMask;

static const uint16_t kPairSchema = 1;
static const uint16_t kConfigSchema = 3;
