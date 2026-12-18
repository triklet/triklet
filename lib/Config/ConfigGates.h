#pragma once

#include "ConfigDefaults.h"
#include "ConfigDocument.h"
#include "ConfigValidate.h"

struct ConfigAgainstPaired
{
    const PairSet *paired;
    const ConfigDocument *stored;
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
