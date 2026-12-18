#include "SwitchEvaluator.h"

SwitchEvaluator::SwitchEvaluator(const Config &cfg)
{
    configure(cfg);
}

SwitchEvaluator::SwitchEvaluator()
    : SwitchEvaluator(Config())
{
}
