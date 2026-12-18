#pragma once

#include <stdint.h>

#include "CameraMode.h"
#include "ControlSample.h"
#include "PushButton.h"
#include "RangeEvaluator.h"

static const uint8_t kSelectorMaxRegions = kCameraCanonicalModes;

static const uint16_t kSelectorDefaultBoundaryUs = 1500;
static const uint16_t kSelectorDefaultLowBoundaryUs = 1250;
static const uint16_t kSelectorDefaultBoundary2Us = 1750;

struct SelectorLayout
{
    uint8_t regions;
    CameraMode modes[kSelectorMaxRegions];
};

SelectorLayout selectorLayout(uint16_t enabledModes, bool cycleLow);

enum class ControlEventKind : uint8_t
{
    None,
    Press,
    Enter,
    Leave,
    Region,
};

inline const char *controlEventKindName(ControlEventKind k)
{
    switch (k)
    {
    case ControlEventKind::None:
        return "None";
    case ControlEventKind::Press:
        return "Press";
    case ControlEventKind::Enter:
        return "Enter";
    case ControlEventKind::Leave:
        return "Leave";
    case ControlEventKind::Region:
        return "Region";
    }
    return "?";
}

struct ControlEvent
{
    ControlEventKind kind;

    CameraMode region;

    ControlEvent()
        : kind(ControlEventKind::None), region(CameraMode::Other) {}

    explicit ControlEvent(ControlEventKind k, CameraMode m = CameraMode::Other)
        : kind(k), region(m) {}
};

struct ControlReading
{
    RangeEvaluator::Thresholds thresholds;

    RangeEvaluator::Thresholds thresholds2;
    uint8_t edges;

    bool active;

    uint8_t region;

    bool baselined;

    ControlReading()
        : thresholds(), thresholds2(), edges(1), active(false), region(0), baselined(false) {}
};

class ControlEvaluator
{
public:
    struct Config
    {
        uint8_t aux = 1;
        Range range = {1700, 2100};
        uint16_t boundaryUs = kSelectorDefaultBoundaryUs;
        uint16_t boundary2Us = kSelectorDefaultBoundary2Us;
        SelectorLayout layout = {2, {CameraMode::Video, CameraMode::Photo, CameraMode::Other}};

        uint16_t hysteresisUs = RangeEvaluator::kDefaultHysteresisUs;
        uint32_t minIntervalMs = PushButton::kDefaultMinIntervalMs;
    };

    virtual ~ControlEvaluator() {}

    virtual void configure(const Config &cfg) = 0;

    virtual ControlEvent update(const ControlSample &s, uint32_t now) = 0;

    virtual bool active() const = 0;

    virtual ControlReading reading() const = 0;

    virtual void rebaseline() = 0;
};
