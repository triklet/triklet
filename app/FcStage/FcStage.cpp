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
bool gUpdating = false;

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
    gUpdating = updating;
    if (updating)
    {
        gHaveSample = false;
        return;
    }

    gLink->update(now);
    gHaveSample = gLink->takeSample(gSample);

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

    cameraOsdView(cameraTruth(), cameraActiveRecord(), in.camera, cameraActiveLazy());

    in.feedbackShows = feedback != nullptr;
    if (feedback != nullptr)
    {
        in.feedback = *feedback;
    }
    in.cameraFunctionOff = cameraFunctionGated();

    osdCompose(in, gElements);
    gOsd->show(gElements);

    if (!gUpdating)
    {
        gOsd->update();
    }
}

const OsdElements &fcStageElements()
{
    return gElements;
}
