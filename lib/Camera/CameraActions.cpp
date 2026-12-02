#include "CameraActions.h"

#include "ActiveCamera.h"

namespace
{

// The enabled canonical modes counted, and the first of them in
// cameraModeBit()'s order. Change Mode's Trigger and Selector tables must
// agree on the order, so they ask it in one place.
void canonicalEnabled(uint16_t enabled, uint8_t &count, uint8_t &first)
{
    count = 0;
    first = 0xFF;
    for (uint8_t m = 0; m < kCameraCanonicalModes; m++)
    {
        if (enabled & cameraModeBit((CameraMode)m))
        {
            count++;
            if (first == 0xFF)
                first = m;
        }
    }
}

// Change Mode's global modes narrowed by what this release can command on the
// record's model, not the driver held. A feature the model does not support is
// omitted from behaviour as well as UI: otherwise a request can target a mode
// sendMode refuses and the command is lost, for the Trigger with no way back
// round the cycle.
uint16_t effectiveModes(const CameraRecord *active, uint16_t enabledModes)
{
    return (uint16_t)(enabledModes & cameraProfileFor(active->model).drivableModes);
}

} // namespace

bool recordDecidable(const CameraTruth &truth, bool trigger)
{
    if (!truth.commandable() || !truth.mode().valid)
    {
        return false;
    }
    // The camera's word decides a Trigger's start or stop: with no
    // valid recording state there is nothing to decide from.
    return !trigger || truth.mode().value != CameraMode::Video || truth.recording().valid;
}

RecordDecision recordDecision(const CameraTruth &truth, bool commandPending)
{
    // Lost while unavailable or while a command awaits acknowledgement;
    // never queued, never retried blind.
    if (commandPending || !recordDecidable(truth, true))
    {
        return RecordDecision::None;
    }
    switch (truth.mode().value)
    {
    case CameraMode::Photo:
    case CameraMode::Burst:
        // A burst is one shutter press: the camera runs the
        // burst it is set up for, so it is the same decision as a still.
        return RecordDecision::Still;
    case CameraMode::Video:
        return truth.recording().value ? RecordDecision::Stop : RecordDecision::Start;
    case CameraMode::Other:
        // Record acts only in Video, Photo and Burst. In
        // any other mode the activation is lost whatever the driver knows about
        // it: operating a timelapse or slow-motion preset would be a
        // specification change.
        return RecordDecision::None;
    }
    return RecordDecision::None;
}

RecordDecision recordEdgeDecision(const CameraTruth &truth, bool entering, bool commandPending,
                                  bool &lost)
{
    // The one-shot rule, as the Trigger's table opens: unavailable, or a prior
    // command still awaiting its acknowledgement, and the edge is lost. No
    // confirmed mode is the same answer: Record acts only in the canonical
    // modes and the bridge cannot tell which it is in.
    lost = true;
    if (commandPending || !recordDecidable(truth, false))
    {
        return RecordDecision::None;
    }
    switch (truth.mode().value)
    {
    case CameraMode::Photo:
    case CameraMode::Burst:
        // Capture Start is one still capture (in Burst, one burst) and Capture
        // Stop has no camera operation, so the Leave is not counted lost.
        lost = false;
        return entering ? RecordDecision::Still : RecordDecision::None;
    case CameraMode::Video:
        // truth.recording() is not read: a Record switch never inspects
        // recording state before either operation, the difference from
        // recordDecision().
        lost = false;
        return entering ? RecordDecision::Start : RecordDecision::Stop;
    case CameraMode::Other:
        // Record acts only in the canonical modes. An edge in
        // any other mode is lost whatever the driver knows, and `lost` is right
        // here, unlike Photo's Leave: the pilot asked for something.
        return RecordDecision::None;
    }
    return RecordDecision::None;
}

bool selectorModeDecision(uint16_t enabledModes, const CameraProfile &profile, CameraMode region,
                          CameraMode &target, bool &lost)
{
    lost = true;
    // Masked to the canonical domain once, as changeModeDecision() does. The
    // layout is the enabled modes, the same for every camera, so the
    // region resolves against them and not against what the camera provides:
    // narrowed first, a camera providing one of three enabled modes would read
    // as one enabled mode and every region would command it.
    const uint16_t enabled = (uint16_t)(enabledModes & kCameraCanonicalModeMask);
    if (enabled == 0)
        return false;

    uint8_t count = 0, first = 0xFF;
    canonicalEnabled(enabled, count, first);

    if (count == 1)
    {
        // With one enabled mode both regions command it, and
        // the boundary is kept because it is the edge the control acts on. A
        // region is explicit and never suppressed, as in
        // changeModeDecision()'s row of the same shape.
        target = (CameraMode)first;
    }
    else
    {
        // Two or three enabled: the region entered names the mode, whatever the
        // camera is in. SelectorEvaluator only names an enabled canonical mode
        // (selectorLayout), but `region` arrives from a caller and Other is
        // never a target.
        if (!cameraModeCanonical(region))
            return false;
        target = region;
    }

    // A dead region: a mode the model lacks is sent nothing, and that is
    // the rule working, not a press lost. The same reading the camera's card
    // notes, so the two never disagree about one camera.
    if (cameraModesLacked(profile) & cameraModeBit(target))
    {
        lost = false;
        return false;
    }
    // The support gate as effectiveModes() applies it: a mode this release
    // cannot command on the model is never targeted. Not lacked and not
    // drivable is an unconfirmed profile, and its press is lost, not dead.
    return (profile.drivableModes & cameraModeBit(target)) != 0;
}

bool changeModeDecision(const CameraTruth &truth, uint16_t enabledModes, bool commandPending,
                        CameraMode &target)
{
    if (commandPending || !truth.commandable() || !truth.mode().valid)
    {
        return false;
    }
    // Only the canonical modes are walked: Other is a mode the camera can be in
    // and never one the bridge sends. Masking once makes that
    // structural rather than left to ConfigValidate's refusal of a bit outside
    // kEnableableModes; a mask naming Other alone reads as empty.
    const uint16_t enabled = (uint16_t)(enabledModes & kCameraCanonicalModeMask);
    if (enabled == 0)
        return false; // row 1: nothing enabled, nothing sent

    const uint8_t current = (uint8_t)truth.mode().value;
    const bool inList = cameraModeCanonical(truth.mode().value) &&
                        (enabled & cameraModeBit(truth.mode().value)) != 0;

    uint8_t count = 0, first = 0xFF;
    canonicalEnabled(enabled, count, first);

    if (count == 1)
    {
        // Every press sends the one enabled mode, a camera already in it
        // included: redundant and harmless.
        target = (CameraMode)first;
        return true;
    }
    if (!inList)
    {
        // The camera is in Other, or in a canonical mode that is not enabled:
        // the first enabled mode in the order Video, Photo, Burst. This is the
        // way back out of OTH.
        target = (CameraMode)first;
        return true;
    }
    // Two or three enabled and the camera is in one of them: the next enabled
    // mode in the cycle Video -> Photo -> Burst -> Video.
    for (uint8_t step = 1; step <= kCameraCanonicalModes; step++)
    {
        const uint8_t m = (uint8_t)((current + step) % kCameraCanonicalModes);
        if (enabled & cameraModeBit((CameraMode)m))
        {
            target = (CameraMode)m;
            return true;
        }
    }
    return false;
}

CameraActions::CameraActions(const ActiveCamera &active, CameraTruth &truth)
    : active_(active), truth_(truth), lost_(0), sent_(RecordDecision::None)
{
}

RecordDecision CameraActions::record(uint32_t now)
{
    // No active camera is no driver: the press is lost. The decision
    // below would refuse it too, but this refusal needs no driver to ask.
    CameraDriver *driver = active_.driver();
    if (driver == nullptr)
    {
        lost_++;
        return RecordDecision::None;
    }
    const RecordDecision d = recordDecision(truth_, driver->commandPending());

    // The decision goes to the driver whole, not flattened to a boolean: the
    // Nano's still is a different frame from its record control
    // (CameraDriver::sendRecord). None is the lost press and reaches no driver.
    const bool sent = d != RecordDecision::None && driver->sendRecord(d, now);

    if (!sent)
    {
        lost_++;
        return RecordDecision::None;
    }
    sent_ = d; // what update() will be acknowledging
    return d;
}

RecordDecision CameraActions::recordEdge(bool entering, uint32_t now)
{
    CameraDriver *driver = active_.driver();
    if (driver == nullptr)
    {
        lost_++;
        return RecordDecision::None;
    }

    bool lost = false;
    const RecordDecision d = recordEdgeDecision(truth_, entering, driver->commandPending(), lost);
    if (d == RecordDecision::None)
    {
        // The one place the two Nones are told apart: a Record switch's
        // Photo Leave is not a lost command; everything else is a lost
        // one-shot command, counted for DIAG.
        if (lost)
            lost_++;
        return RecordDecision::None;
    }

    if (!driver->sendRecord(d, now))
    {
        lost_++;
        return RecordDecision::None;
    }
    sent_ = d; // what update() will be acknowledging
    return d;
}

bool CameraActions::setMode(const CameraRecord *active, uint16_t enabledModes, CameraMode region,
                            uint32_t now)
{
    CameraMode target;
    CameraDriver *driver = active_.driver();
    if (active == nullptr || driver == nullptr)
    {
        lost_++;
        return false;
    }
    // The record's model, not the driver held, as effectiveModes()
    // reads it.
    bool lost = true;
    if (!selectorModeDecision(enabledModes, cameraProfileFor(active->model), region, target, lost))
    {
        // As recordEdge(): a dead region's None is not a lost command.
        if (lost)
            lost_++;
        return false;
    }
    // The one-shot rule without the confirmed-mode test: a Selector resolves
    // against no camera state, so an unknown mode is no reason to drop the
    // region: the command is what establishes one.
    if (driver->commandPending() || !truth_.commandable() || !driver->sendMode(target, now))
    {
        lost_++;
        return false;
    }
    return true;
}

bool CameraActions::changeMode(const CameraRecord *active, uint16_t enabledModes, uint32_t now)
{
    CameraMode target;
    CameraDriver *driver = active_.driver();
    if (active == nullptr || driver == nullptr)
    {
        lost_++;
        return false;
    }
    const uint16_t effective = effectiveModes(active, enabledModes);
    if (!changeModeDecision(truth_, effective, driver->commandPending(), target) ||
        !driver->sendMode(target, now))
    {
        lost_++;
        return false;
    }
    return true;
}

void CameraActions::update(uint32_t now)
{
    CameraDriver *driver = active_.driver();
    if (driver == nullptr)
    {
        return;
    }
    CameraCommand which;
    CameraCommandOutcome outcome;
    while (driver->takeCommandOutcome(which, outcome))
    {
        if (outcome == CameraCommandOutcome::Acked)
        {
            // REC STOP's anchor and clear, and the capture latch's: a delivered
            // command, never the input.
            truth_.commandDelivered(which);
            // Only this object knows what the press was (ShutterOn carries a
            // clip and a still alike, and the mode may have moved), so it says
            // so from the decision record() kept.
            if (which == CameraCommand::ShutterOn && sent_ == RecordDecision::Still)
            {
                truth_.captureDelivered(now);
            }
        }
        // Refused or Failed: nothing to anchor, and never a blind retry.
        sent_ = RecordDecision::None;
    }
}
