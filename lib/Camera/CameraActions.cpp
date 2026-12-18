#include "CameraActions.h"

#include "ActiveCamera.h"

namespace
{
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
    return !trigger || truth.mode().value != CameraMode::Video || truth.recording().valid;
}

RecordDecision recordDecision(const CameraTruth &truth, bool commandPending)
{
    if (commandPending || !recordDecidable(truth, true))
    {
        return RecordDecision::None;
    }
    switch (truth.mode().value)
    {
    case CameraMode::Photo:
    case CameraMode::Burst:
        return RecordDecision::Still;
    case CameraMode::Video:
        return truth.recording().value ? RecordDecision::Stop : RecordDecision::Start;
    case CameraMode::Other:
        return RecordDecision::None;
    }
    return RecordDecision::None;
}

RecordDecision recordEdgeDecision(const CameraTruth &truth, bool entering, bool commandPending,
                                  bool &lost)
{
    lost = true;
    if (commandPending || !recordDecidable(truth, false))
    {
        return RecordDecision::None;
    }
    switch (truth.mode().value)
    {
    case CameraMode::Photo:
    case CameraMode::Burst:
        lost = false;
        return entering ? RecordDecision::Still : RecordDecision::None;
    case CameraMode::Video:
        lost = false;
        return entering ? RecordDecision::Start : RecordDecision::Stop;
    case CameraMode::Other:
        return RecordDecision::None;
    }
    return RecordDecision::None;
}

bool selectorModeDecision(uint16_t enabledModes, const CameraProfile &profile, CameraMode region,
                          CameraMode &target, bool &lost)
{
    lost = true;
    const uint16_t enabled = (uint16_t)(enabledModes & kCameraCanonicalModeMask);
    if (enabled == 0)
        return false;

    uint8_t count = 0, first = 0xFF;
    canonicalEnabled(enabled, count, first);

    if (count == 1)
    {
        target = (CameraMode)first;
    }
    else
    {
        if (!cameraModeCanonical(region))
            return false;
        target = region;
    }

    if (cameraModesLacked(profile) & cameraModeBit(target))
    {
        lost = false;
        return false;
    }
    return (profile.drivableModes & cameraModeBit(target)) != 0;
}

bool changeModeDecision(const CameraTruth &truth, uint16_t enabledModes, bool commandPending,
                        CameraMode &target)
{
    if (commandPending || !truth.commandable() || !truth.mode().valid)
    {
        return false;
    }
    const uint16_t enabled = (uint16_t)(enabledModes & kCameraCanonicalModeMask);
    if (enabled == 0)
        return false;

    const uint8_t current = (uint8_t)truth.mode().value;
    const bool inList = cameraModeCanonical(truth.mode().value) &&
                        (enabled & cameraModeBit(truth.mode().value)) != 0;

    uint8_t count = 0, first = 0xFF;
    canonicalEnabled(enabled, count, first);

    if (count == 1)
    {
        target = (CameraMode)first;
        return true;
    }
    if (!inList)
    {
        target = (CameraMode)first;
        return true;
    }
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
    CameraDriver *driver = active_.driver();
    if (driver == nullptr)
    {
        lost_++;
        return RecordDecision::None;
    }
    const RecordDecision d = recordDecision(truth_, driver->commandPending());

    const bool sent = d != RecordDecision::None && driver->sendRecord(d, now);

    if (!sent)
    {
        lost_++;
        return RecordDecision::None;
    }
    sent_ = d;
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
        if (lost)
            lost_++;
        return RecordDecision::None;
    }

    if (!driver->sendRecord(d, now))
    {
        lost_++;
        return RecordDecision::None;
    }
    sent_ = d;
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
    bool lost = true;
    if (!selectorModeDecision(enabledModes, cameraProfileFor(active->model), region, target, lost))
    {
        if (lost)
            lost_++;
        return false;
    }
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
            truth_.commandDelivered(which);
            if (which == CameraCommand::ShutterOn && sent_ == RecordDecision::Still)
            {
                truth_.captureDelivered(now);
            }
        }
        sent_ = RecordDecision::None;
    }
}
