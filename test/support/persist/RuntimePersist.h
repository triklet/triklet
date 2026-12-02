#pragma once

class ConfigRuntime;

// Camera's persistence functions (PairPersist.h) as the native suites bind
// them: on the runtime of the rig built last, which each rig sets as it is
// built.
extern ConfigRuntime *persistRuntime;
