#include "ControlsStage.h"

#include "CameraStack.h"
#include "ControlRoute.h"
#include "FcStage.h"
#include "SetupStage.h"

namespace
{

ControlSet gControls;

} // namespace

const ControlSet &controlsStageSet()
{
    return gControls;
}

void controlsStageUpdate(uint32_t now, const BridgeConfig &bridge, bool run)
{
    gControls.configure(bridge);

    ControlSample s;
    if (!fcStagePassSample(s))
    {
        return;
    }

    ControlEvent ev[ControlSet::kActions];
    gControls.update(s, now, ev);

    for (uint8_t a = 0; a < ControlSet::kActions; a++)
    {
        setupNoteControlEvent((ControlAction)a, ev[a], now);
    }

    if (!controlsRouteOpen(run, setupControlsLive(), fcStageLink().cameraControlPermitted(), !cameraFunctionGated()))
    {
        return;
    }

    const ControlEvent &record = ev[(uint8_t)ControlAction::Record];
    switch (record.kind)
    {
    case ControlEventKind::Press:
        cameraRecordPress(now);
        break;
    case ControlEventKind::Enter:
        cameraRecordEdge(true, now);
        break;
    case ControlEventKind::Leave:
        cameraRecordEdge(false, now);
        break;
    default:
        break;
    }

    const ControlEvent &mode = ev[(uint8_t)ControlAction::Mode];
    switch (mode.kind)
    {
    case ControlEventKind::Press:
        cameraModePress(bridge.enabledModes, now);
        break;
    case ControlEventKind::Region:
        cameraModeRegion(bridge.enabledModes, mode.region, now);
        break;
    default:
        break;
    }

    if (ev[(uint8_t)ControlAction::SwitchCamera].kind == ControlEventKind::Press)
    {
        cameraSwitchPress(now);
        gControls.rebaseline();
    }

    for (uint8_t a = 0; a < ControlSet::kActions; a++)
    {
        setupNotePressSent((ControlAction)a, ev[a]);
    }
}
