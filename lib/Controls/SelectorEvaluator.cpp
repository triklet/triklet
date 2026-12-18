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
        if (!s.valid)
        {
            return ControlEvent();
        }
        baseline(s);
        epoch_ = s.epoch;
        haveEpoch_ = true;
        return ControlEvent();
    }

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
