#include "SelectorEvaluator.h"

SelectorEvaluator::SelectorEvaluator(const Config &cfg)
    : aux_(1), layout_(), edges_(1), edge_{RangeEvaluator(Range{0, 0}), RangeEvaluator(Range{0, 0})},
      spacing_(), runRegion_(kNone), consecutive_(0), fired_(kNone), epoch_(0), haveEpoch_(false)
{
    configure(cfg);
}

SelectorEvaluator::SelectorEvaluator()
    : SelectorEvaluator(Config())
{
}

void SelectorEvaluator::configure(const Config &cfg)
{
    aux_ = cfg.aux;
    layout_ = cfg.layout;
    // The clamp keeps a hand-built Config from indexing past edge_.
    edges_ = (layout_.regions >= 2 && layout_.regions <= kSelectorMaxRegions)
                 ? (uint8_t)(layout_.regions - 1)
                 : 1;
    edge_[0] = RangeEvaluator(Range{cfg.boundaryUs, kNoCeiling}, cfg.hysteresisUs);
    edge_[1] = RangeEvaluator(Range{cfg.boundary2Us, kNoCeiling}, cfg.hysteresisUs);
    spacing_ = MinInterval(cfg.minIntervalMs);

    rebaseline();
}

uint8_t SelectorEvaluator::region() const
{
    uint8_t r = 0;
    for (uint8_t e = 0; e < edges_; e++)
    {
        if (edge_[e].active())
            r++;
    }
    return r;
}

// The re-baseline without a press and the latch initialisation, as the edge
// pair takes them: every latch from the nominal edge, the region found
// consumed. A frame too short for the channel adopts the low region, as the
// edge pair adopts "not in range".
void SelectorEvaluator::baseline(const ControlSample &s)
{
    uint16_t v = 0;
    if (s.aux(aux_, v))
    {
        for (uint8_t e = 0; e < edges_; e++)
            edge_[e].baseline(v);
    }
    else
    {
        for (uint8_t e = 0; e < edges_; e++)
            edge_[e].baseline(RangeEvaluator::kAxisMinUs);
    }
    fired_ = region();
    runRegion_ = kNone;
    consecutive_ = 0;
}

ControlEvent SelectorEvaluator::update(const ControlSample &s, uint32_t now)
{
    if (!haveEpoch_ || s.epoch != epoch_)
    {
        // The first qualified sample establishes the baseline.
        if (!s.valid)
        {
            return ControlEvent();
        }
        baseline(s);
        epoch_ = s.epoch;
        haveEpoch_ = true;
        return ControlEvent();
    }

    // An invalid or too-short sample freezes the
    // latches and breaks the run; what was consumed stays consumed.
    uint16_t v = 0;
    if (!s.valid || !s.aux(aux_, v))
    {
        runRegion_ = kNone;
        consecutive_ = 0;
        return ControlEvent();
    }

    for (uint8_t e = 0; e < edges_; e++)
        edge_[e].update(v);
    const uint8_t r = region();

    // Regions this sample is not in are re-armed, so a consumed entry survives
    // only while the control stays put.
    if (fired_ != r)
        fired_ = kNone;

    if (runRegion_ != r)
    {
        runRegion_ = r;
        consecutive_ = 0;
    }
    if (consecutive_ < 2)
        consecutive_++;

    if (consecutive_ < 2 || fired_ == r)
    {
        return ControlEvent();
    }

    // Consumed whether or not emitted: a crossing inside the minimum interval
    // is discarded, not deferred.
    fired_ = r;
    if (!spacing_.admit(now))
    {
        return ControlEvent();
    }
    return ControlEvent(ControlEventKind::Region, layout_.modes[r]);
}

ControlReading SelectorEvaluator::reading() const
{
    ControlReading out;
    out.thresholds = edge_[0].thresholds();
    if (edges_ > 1)
    {
        out.thresholds2 = edge_[1].thresholds();
    }
    out.edges = edges_;
    out.active = edge_[0].active();
    out.region = region();
    out.baselined = haveEpoch_;
    return out;
}

SelectorLayout selectorLayout(uint16_t enabledModes, bool cycleLow)
{
    CameraMode inOrder[kSelectorMaxRegions];
    uint8_t n = 0;
    for (uint8_t m = 0; m < kCameraCanonicalModes && n < kSelectorMaxRegions; m++)
    {
        if (enabledModes & cameraModeBit((CameraMode)m))
            inOrder[n++] = (CameraMode)m;
    }
    if (n == 0)
    {
        inOrder[n++] = CameraMode::Video;
    }

    SelectorLayout out;
    // One enabled mode keeps its boundary, and both regions command it.
    if (n == 1)
    {
        inOrder[n++] = inOrder[0];
    }
    out.regions = n;
    for (uint8_t i = 0; i < kSelectorMaxRegions; i++)
    {
        out.modes[i] = (i < n) ? (cycleLow ? inOrder[i] : inOrder[n - 1 - i]) : CameraMode::Other;
    }
    return out;
}
