#include "FcStage.h"

#include <optional>

#include "CameraStack.h"
#include "OsdWriter.h"

namespace
{

FcLink *gLink = nullptr;
std::optional<OsdWriter> gOsd;

ControlSample gSample;
bool gHaveSample = false;
bool gUpdating = false; // this pass's word from fcStageUpdate, for the write

OsdElements gElements = {};

} // namespace

void fcStageBegin(FcLink &link, bool osdSend)
{
    gLink = &link;
    gOsd.emplace(link);
    gOsd->startWith(osdSend);
}

void fcStageUpdate(uint32_t now, bool updating, bool osdSend)
{
    // Nothing is asked of the FC while an update holds the session. The FC
    // answers only what it is asked, so the one transaction cut short is a
    // single timeout, and continuity needs two (FcLink::kContinuityTimeouts).
    gUpdating = updating;
    if (updating)
    {
        gHaveSample = false;
        return;
    }

    // Drains the port and advances identification or the selected firmware.
    gLink->update(now);
    gHaveSample = gLink->takeSample(gSample);

    // The writer acts only on a change, so a committed preference is in force
    // with nothing told. A bind's deliberate disconnect shows blank, never
    // OFFLINE; its end puts the owned-slot initialisation through again.
    gOsd->setSendPreference(osdSend && cameraPairing().releasedSlot() == 0);
}

const FcLink &fcStageLink()
{
    return *gLink;
}

bool fcStagePassSample(ControlSample &out)
{
    if (gHaveSample)
    {
        out = gSample;
    }
    return gHaveSample;
}

void fcStageShow(OsdViewMode mode, const OsdElements *feedback)
{
    OsdComposeInputs in;
    in.mode = mode;

    // Camera held or not, the view goes through cameraOsdView, which shows no
    // camera as OFFLINE rather than VID READY.
    cameraOsdView(cameraTruth(), cameraActiveRecord(), in.camera, cameraActiveLazy());

    in.feedbackShows = feedback != nullptr;
    if (feedback != nullptr)
    {
        in.feedback = *feedback;
    }
    in.cameraFunctionOff = cameraFunctionGated();

    osdCompose(in, gElements);
    gOsd->show(gElements);

    // Queued here, so the next pass's link update sends it, ahead of a poll
    // falling due there.
    if (!gUpdating)
    {
        gOsd->update();
    }
}

const OsdElements &fcStageElements()
{
    return gElements;
}
