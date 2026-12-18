#pragma once

#include <stdint.h>

#include "ControlEvaluator.h"
#include "MinInterval.h"
#include "RangeEvaluator.h"

class SelectorEvaluator : public ControlEvaluator
{
public:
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
    SelectorLayout layout_;
    uint8_t edges_;
    RangeEvaluator edge_[kSelectorMaxRegions - 1];
    MinInterval spacing_;

    uint8_t runRegion_;
    uint8_t consecutive_;
    uint8_t fired_;

    uint32_t epoch_;
    bool haveEpoch_;
};
