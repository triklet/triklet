#include "ControlPolicy.h"

// The hooks configure() calls are pure in the base, so the derived constructor
// body is the earliest they resolve.
ControlPolicy::ControlPolicy(const Config &cfg)
{
    configure(cfg);
}

ControlPolicy::ControlPolicy()
    : ControlPolicy(Config())
{
}
