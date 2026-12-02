#pragma once

#include <stdint.h>

#include "ControlEvaluator.h"
#include "MinInterval.h"
#include "RangeEvaluator.h"

// The Change Mode Selector: one region per enabled mode (selectorLayout);
// entering a region commands its mode. With one enabled mode the boundary
// stays and both regions command that mode.
//
// Each boundary is a one-sided RangeEvaluator over {boundary, kNoCeiling}; the
// region is the number of latched edges. Not two edge pairs: a flick across
// both boundaries would command the middle mode and lose the one selected.
class SelectorEvaluator : public ControlEvaluator
{
public:
    // The top of each one-sided edge: no upper bound.
    static const uint16_t kNoCeiling = 0xFFFF;

    SelectorEvaluator();
    explicit SelectorEvaluator(const Config &cfg);

    void configure(const Config &cfg) override;
    ControlEvent update(const ControlSample &s, uint32_t now) override;
    bool active() const override { return edge_[0].active(); }
    ControlReading reading() const override;
    void rebaseline() override { haveEpoch_ = false; }

private:
    static const uint8_t kNone = 0xFF;

    void baseline(const ControlSample &s);
    uint8_t region() const;

    uint8_t aux_;
    SelectorLayout layout_; // which mode each region commands
    uint8_t edges_;         // layout_.regions - 1: one or two boundaries
    RangeEvaluator edge_[kSelectorMaxRegions - 1];
    MinInterval spacing_; // one per control

    // One PushButton per region, folded: a sample is in one region.
    uint8_t runRegion_;   // the region the current run of samples is in, or kNone
    uint8_t consecutive_; // samples in that run
    uint8_t fired_;       // the region whose entry has been consumed, or kNone

    uint32_t epoch_;
    bool haveEpoch_;
};
