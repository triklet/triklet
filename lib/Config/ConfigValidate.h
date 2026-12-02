#pragma once

#include <stdint.h>

#include "ConfigDocument.h"

// Invalid documents are refused, never coerced.

// The part of the document a refusal names.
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

// The spellings the Setup page shows for a refusal.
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
    uint8_t slot;   // the entry refused, 0 for the whole document
    uint8_t holder; // an OSD name refusal's other camera, else 0

    Verdict()
        : ok(true), field(ConfigField::None), reason(ConfigReason::Ok), slot(0), holder(0) {}
};

class ConfigValidate
{
public:
    // Load's gate: the rules internal to the document.
    static Verdict checkDocument(const ConfigDocument &doc);

    // Commit's gate: checkDocument, every configured slot paired, and every
    // control reachable on the 900-2100 us axis. A control unchanged from
    // `stored` skips the reachability check.
    static Verdict check(const ConfigDocument &doc, const PairSet &paired,
                         const ConfigDocument *stored = nullptr);
};

class PairValidate
{
public:
    // Slots unique and in range, bond length within the layout. The model is
    // not checked, so a record for a model this image does not serve is kept.
    static Verdict check(const PairSet &paired);
};
