#pragma once

#include <stdint.h>

#include "ArmedReading.h"

void fcLinkBegin();

void fcLinkUpdate(uint32_t now);

uint32_t fcLinkBaud();

void fcLinkRequestArmedReading(uint32_t deadline);
bool fcLinkTakeArmedReading(ArmedReading &out);

#if defined(CB_MAINT_BENCH)
class Print;

Print &fcLinkBenchOut();
#endif
