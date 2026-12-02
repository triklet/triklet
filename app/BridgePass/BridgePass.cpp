#include "BridgePass.h"

#include "CameraStack.h"
#include "ControlsStage.h"
#include "FcStage.h"
#include "OsdCompose.h"
#include "SetupStage.h"
#include "SetupSubstate.h"

namespace
{

OsdViewMode osdViewMode(BridgeMode mode)
{
    switch (mode)
    {
    case BridgeMode::Setup:
        return OsdViewMode::Setup;
    case BridgeMode::Run:
        return OsdViewMode::Run;
    case BridgeMode::Boot:
        break;
    }
    return OsdViewMode::Boot;
}

} // namespace

void bridgePass(uint32_t now, const HostFacts &host)
{
    // Nothing is asked of the FC or the camera while an update holds the
    // session. Read once: the server's task can move the claim mid-pass.
    const bool updating = setupSubstate() == SetupSubstate::FirmwareUpdate;
    fcStageUpdate(now, updating, host.bridge.osdSend);
    cameraStackUpdate(now, host.mode == BridgeMode::Setup, updating);
    controlsStageUpdate(now, host.bridge, host.mode == BridgeMode::Run);
    // The pass that enters Setup runs its session.
    const BridgeMode mode = bridgeHostAfterControls(now);
    const bool setup = mode == BridgeMode::Setup;
    if (setup)
    {
        ControlSample sample;
        setupStageUpdate(now, fcStagePassSample(sample) ? &sample : nullptr);
    }
    // Switch Camera, a removal and a bind's release land after the camera step.
    cameraStackSettle(now);
    OsdElements feedback;
    const bool shows = bridgeHostBeforeOsd(now, feedback);
    fcStageShow(osdViewMode(mode), shows ? &feedback : nullptr);
    if (setup)
    {
        bridgeHostServe(now);
    }
}
