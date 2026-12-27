#pragma once

#include <stdint.h>

#include "ConfigDocument.h"
#include "ControlSample.h"

enum class ConfigField : uint8_t
{
    None,
    EnabledModes,
    RecordControl,
    ModeControl,
    SwitchCameraControl,
    SetupSsid,
    CameraSlot,
    CameraOsdName,
    CameraPriority,
    PairSlot,
    PairBond,
};

enum class ConfigReason : uint8_t
{
    Ok,
    NoModeEnabled,
    NotAPilotMode,
    KindNotPermittedForAction,
    AuxOutOfRange,
    RangeNotOrdered,
    RangeTooNarrow,
    RangeUnreachable,
    BoundaryOutOfRange,
    BoundariesTooClose,
    OsdNameLength,
    OsdNameCharset,
    OsdNameNotUnique,
    PriorityNotUnique,
    PriorityNotContiguous,
    SlotNotPaired,
    SlotOutOfRange,
    SlotNotUnique,
    SsidLength,
    SsidCharset,
    BondLength,
    UnknownEnumValue,
};

inline const char *configFieldName(ConfigField f)
{
    switch (f)
    {
    case ConfigField::None:
        return "None";
    case ConfigField::EnabledModes:
        return "EnabledModes";
    case ConfigField::RecordControl:
        return "RecordControl";
    case ConfigField::ModeControl:
        return "ModeControl";
    case ConfigField::SwitchCameraControl:
        return "SwitchCameraControl";
    case ConfigField::SetupSsid:
        return "SetupSsid";
    case ConfigField::CameraSlot:
        return "CameraSlot";
    case ConfigField::CameraOsdName:
        return "CameraOsdName";
    case ConfigField::CameraPriority:
        return "CameraPriority";
    case ConfigField::PairSlot:
        return "PairSlot";
    case ConfigField::PairBond:
        return "PairBond";
    }
    return "?";
}

inline const char *configReasonName(ConfigReason r)
{
    switch (r)
    {
    case ConfigReason::Ok:
        return "Ok";
    case ConfigReason::NoModeEnabled:
        return "NoModeEnabled";
    case ConfigReason::NotAPilotMode:
        return "NotAPilotMode";
    case ConfigReason::KindNotPermittedForAction:
        return "KindNotPermittedForAction";
    case ConfigReason::AuxOutOfRange:
        return "AuxOutOfRange";
    case ConfigReason::RangeNotOrdered:
        return "RangeNotOrdered";
    case ConfigReason::RangeTooNarrow:
        return "RangeTooNarrow";
    case ConfigReason::RangeUnreachable:
        return "RangeUnreachable";
    case ConfigReason::BoundaryOutOfRange:
        return "BoundaryOutOfRange";
    case ConfigReason::BoundariesTooClose:
        return "BoundariesTooClose";
    case ConfigReason::OsdNameLength:
        return "OsdNameLength";
    case ConfigReason::OsdNameCharset:
        return "OsdNameCharset";
    case ConfigReason::OsdNameNotUnique:
        return "OsdNameNotUnique";
    case ConfigReason::PriorityNotUnique:
        return "PriorityNotUnique";
    case ConfigReason::PriorityNotContiguous:
        return "PriorityNotContiguous";
    case ConfigReason::SlotNotPaired:
        return "SlotNotPaired";
    case ConfigReason::SlotOutOfRange:
        return "SlotOutOfRange";
    case ConfigReason::SlotNotUnique:
        return "SlotNotUnique";
    case ConfigReason::SsidLength:
        return "SsidLength";
    case ConfigReason::SsidCharset:
        return "SsidCharset";
    case ConfigReason::BondLength:
        return "BondLength";
    case ConfigReason::UnknownEnumValue:
        return "UnknownEnumValue";
    }
    return "?";
}

struct Verdict
{
    bool ok;
    ConfigField field;
    ConfigReason reason;
    uint8_t slot;
    uint8_t holder;

    Verdict()
        : ok(true), field(ConfigField::None), reason(ConfigReason::Ok), slot(0), holder(0) {}
};

class ConfigValidate
{
public:
    static Verdict checkDocument(const ConfigDocument &doc);

    static Verdict check(const ConfigDocument &doc, const PairSet &paired,
                         const ConfigDocument *stored = nullptr, uint8_t maxAux = ControlSample::kMaxAux);

    static bool auxAllowed(uint8_t aux, uint8_t saved, uint8_t maxAux)
    {
        return aux <= ControlSample::kMaxAux && (aux <= maxAux || aux == saved);
    }
};

class PairValidate
{
public:
    static Verdict check(const PairSet &paired);
};
