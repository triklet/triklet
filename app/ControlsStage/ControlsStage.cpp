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

    // The set ALWAYS gets the sample: the evaluators hold their latches and
    // re-baselines on it, and a skipped pass is a crossing missed. The Setup
    // gate is on the ROUTING alone.
    ControlEvent ev[ControlSet::kActions];
    gControls.update(s, now, ev);

    // The Setup monitor's WOULD PRESS, offered to the session unconditionally;
    // setupNoteControlEvent() drops it outside Setup and drops a non-event.
    for (uint8_t a = 0; a < ControlSet::kActions; a++)
    {
        setupNoteControlEvent((ControlAction)a, ev[a], now);
    }

    // The routing gate (ControlRoute.h). A sample arriving is not the FC's
    // camera-control permission: the early return above does not cover an FC
    // that is not identified or qualified.
    if (!controlsRouteOpen(run, setupControlsLive(), fcStageLink().cameraControlPermitted(), !cameraFunctionGated()))
    {
        return;
    }

    // Each kind resolves differently: a Trigger's press against
    // camera-confirmed state, a Switch's edge against the confirmed mode alone,
    // a Selector's region against nothing.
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

    // Switch Camera is a Trigger and nothing else.
    if (ev[(uint8_t)ControlAction::SwitchCamera].kind == ControlEventKind::Press)
    {
        cameraSwitchPress(now);
        gControls.rebaseline();
    }

    // The Setup monitor's `sent:`, a loop like WOULD PRESS above so that every
    // ControlAction gets its mark. setupNotePressSent() drops a None as
    // setupNoteControlEvent() does.
    for (uint8_t a = 0; a < ControlSet::kActions; a++)
    {
        setupNotePressSent((ControlAction)a, ev[a]);
    }
}
