#pragma once

#include <stdint.h>

#include "ControlSample.h"
#include "FcLink.h"
#include "OsdCompose.h"
#include "OsdFormatter.h"

// The flight controller's pass over the link its host builds: the pass's one
// sample, the two OSD elements and their writer. One task runs all of it.

// BOOT. The link outlives the stage. osdSend is the stored preference: off
// writes nothing, the owned-slot initialisation included.
void fcStageBegin(FcLink &link, bool osdSend);

// Every pass after fcStageBegin(), before anything reads the sample. While
// an update holds the session nothing is asked of the FC and the pass has no
// sample. osdSend off, or a bind that released the active camera, stops the
// writer sending.
void fcStageUpdate(uint32_t now, bool updating, bool osdSend);

// After fcStageBegin().
const FcLink &fcStageLink();

// Every reader gets the same sample; false on a pass without one.
bool fcStagePassSample(ControlSample &out);

// After fcStageBegin() and everything it reads. `feedback` is Setup entry's
// elements while they show, else null. Composes the elements and queues the
// next due write, which the next fcStageUpdate() sends; none while updating.
void fcStageShow(OsdViewMode mode, const OsdElements *feedback);

// The last elements shown, for the page's preview.
const OsdElements &fcStageElements();
