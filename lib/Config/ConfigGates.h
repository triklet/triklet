#pragma once

#include "ConfigDefaults.h"
#include "ConfigDocument.h"
#include "ConfigValidate.h"

// Store callbacks that close over a paired set.

// Commit's gate. A control unchanged from `stored` skips the reachability
// check.
struct ConfigAgainstPaired
{
    const PairSet *paired;
    const ConfigDocument *stored; // omitted in an aggregate init: null
    Verdict operator()(const ConfigDocument &d) const
    {
        return ConfigValidate::check(d, *paired, stored);
    }
};

struct ConfigDefaultsAround
{
    const PairSet *paired;
    ConfigDocument operator()() const { return ConfigDefaults::make(*paired); }
};

struct PairSetEmpty
{
    PairSet operator()() const { return PairSet(); }
};
