#pragma once

#include <stdint.h>

// A Setup request per press of the local input; nothing on a target without
// one.
void buttonBegin();

// One sample every SetupButton::kSampleMs, in RUN only.
void buttonUpdate(uint32_t now);
