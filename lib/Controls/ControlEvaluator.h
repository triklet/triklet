#pragma once

#include <stdint.h>

#include "CameraMode.h"
#include "ControlSample.h"
#include "PushButton.h"
#include "RangeEvaluator.h"

// One interface over the three control types. Each emits on a crossing, never
// a position, and says nothing of what the event means (CameraActions).

static const uint8_t kSelectorMaxRegions = kCameraCanonicalModes;

// A Selector's default boundaries: the middle of the axis with two regions;
// with three, either side of a 1000/1500/2000 us switch's centre.
static const uint16_t kSelectorDefaultBoundaryUs = 1500;
static const uint16_t kSelectorDefaultLowBoundaryUs = 1250;
static const uint16_t kSelectorDefaultBoundary2Us = 1750;

// Regions low to high: enabled modes as Video, Photo, Burst, reversed when
// cycleLow is false. One mode gives two regions; none reads as Video.
struct SelectorLayout
{
    uint8_t regions;
    CameraMode modes[kSelectorMaxRegions];
};

SelectorLayout selectorLayout(uint16_t enabledModes, bool cycleLow);

enum class ControlEventKind : uint8_t
{
    None,   // this sample crossed nothing
    Press,  // Trigger: outside -> inside
    Enter,  // Switch: outside -> inside
    Leave,  // Switch: inside -> outside
    Region, // Selector: a boundary crossed, `region` naming the side entered
};

// The Setup page's spelling. No default, so a new kind is a compile error.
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

    CameraMode region; // only for Region; Other (never a target) otherwise

    ControlEvent()
        : kind(ControlEventKind::None), region(CameraMode::Other) {}

    explicit ControlEvent(ControlEventKind k, CameraMode m = CameraMode::Other)
        : kind(k), region(m) {}
};

// The Setup monitor's view of one control, taken from the evaluator so it
// shows the thresholds update() applies, not the stored geometry. A Selector
// has one {boundary, kNoCeiling} per boundary.
struct ControlReading
{
    RangeEvaluator::Thresholds thresholds; // the hysteresis, as applied

    RangeEvaluator::Thresholds thresholds2; // second boundary, when edges is 2
    uint8_t edges;                          // 1, or 2 for a three-region Selector

    bool active; // the (first) latch

    uint8_t region; // Selector: boundaries latched; edge pairs: 0 or 1

    bool baselined; // false: active means nothing yet

    ControlReading()
        : thresholds(), thresholds2(), edges(1), active(false), region(0), baselined(false) {}
};

class ControlEvaluator
{
public:
    // One shape for all three kinds, built by ControlSet from ControlConfig
    // plus two tuning constants the stored document lacks.
    struct Config
    {
        uint8_t aux = 1;                                                                        // AUX number, 1-based
        Range range = {1700, 2100};                                                             // Trigger, Switch
        uint16_t boundaryUs = kSelectorDefaultBoundaryUs;                                       // Selector: the (lower) boundary
        uint16_t boundary2Us = kSelectorDefaultBoundary2Us;                                     // Selector: the upper one, three regions only
        SelectorLayout layout = {2, {CameraMode::Video, CameraMode::Photo, CameraMode::Other}}; // Selector

        uint16_t hysteresisUs = RangeEvaluator::kDefaultHysteresisUs;
        uint32_t minIntervalMs = PushButton::kDefaultMinIntervalMs;
    };

    virtual ~ControlEvaluator() {}

    // The next qualified sample re-baselines, as on an epoch change.
    virtual void configure(const Config &cfg) = 0;

    // None on a re-baseline and while the sample is not valid.
    virtual ControlEvent update(const ControlSample &s, uint32_t now) = 0;

    // The latch alone, cheaper than reading() on the sample path.
    virtual bool active() const = 0;

    virtual ControlReading reading() const = 0;

    // Re-baseline on the next qualified sample, emitting nothing.
    virtual void rebaseline() = 0;
};
