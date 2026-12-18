#pragma once

#include <stdint.h>

#include "ControlSample.h"
#include "FcLink.h"
#include "OsdCompose.h"
#include "OsdFormatter.h"

void fcStageBegin(FcLink &link, bool osdSend);

void fcStageUpdate(uint32_t now, bool updating, bool osdSend);

const FcLink &fcStageLink();

bool fcStagePassSample(ControlSample &out);

void fcStageShow(OsdViewMode mode, const OsdElements *feedback);

const OsdElements &fcStageElements();
