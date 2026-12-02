#include "SwitchEvaluator.h"

// configure() runs here, not in EdgePairEvaluator's constructor: the hooks are
// pure in the base and only here is the vtable in place.
SwitchEvaluator::SwitchEvaluator(const Config &cfg)
{
    configure(cfg);
}

SwitchEvaluator::SwitchEvaluator()
    : SwitchEvaluator(Config())
{
}
