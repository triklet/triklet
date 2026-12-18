#include "ControlPolicy.h"

ControlPolicy::ControlPolicy(const Config &cfg)
{
    configure(cfg);
}

ControlPolicy::ControlPolicy()
    : ControlPolicy(Config())
{
}
