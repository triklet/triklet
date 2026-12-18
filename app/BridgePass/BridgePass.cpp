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
    const bool updating = setupSubstate() == SetupSubstate::FirmwareUpdate;
    fcStageUpdate(now, updating, host.bridge.osdSend && !host.quiet);
    cameraStackUpdate(now, host.mode == BridgeMode::Setup, updating || host.quiet);
    const bool controls = host.mode == BridgeMode::Run && !host.quiet && !host.controlsHeld;
    controlsStageUpdate(now, host.bridge, controls);
    const BridgeMode mode = bridgeHostAfterControls(now);
    const bool setup = mode == BridgeMode::Setup;
    if (setup)
    {
        ControlSample sample;
        setupStageUpdate(now, fcStagePassSample(sample) ? &sample : nullptr);
    }
    cameraStackSettle(now);
    OsdElements feedback;
    const bool shows = bridgeHostBeforeOsd(now, feedback);
    fcStageShow(osdViewMode(mode), shows ? &feedback : nullptr);
    if (setup)
    {
        bridgeHostServe(now);
    }
}
