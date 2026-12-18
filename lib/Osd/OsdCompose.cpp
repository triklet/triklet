#include "OsdCompose.h"

#include "CameraTruth.h"
#include "TextCopy.h"

void osdCompose(const OsdComposeInputs &in, OsdElements &out)
{
    switch (in.mode)
    {
    case OsdViewMode::Boot:
        out = OsdElements();
        return;

    case OsdViewMode::Setup:
    case OsdViewMode::Run:
        if (in.mode == OsdViewMode::Run && in.feedbackShows)
        {
            out = in.feedback;
            return;
        }
        if (in.cameraFunctionOff)
        {
            out = OsdElements();
            return;
        }
        osdFormat(in.camera, out);
        return;
    }
}

namespace
{
CameraMode shownMode(const CameraTruth &truth)
{
    return truth.mode().valid ? truth.mode().value : CameraMode::Other;
}

} // namespace

void cameraOsdView(const CameraTruth &truth, const CameraRecord *active, OsdView &out, CameraLazy lazy)
{
    out = OsdView();
    out.lazy = lazy;
    copyBounded(out.name, active != nullptr ? active->osdName : "", kOsdNameChars);

    if (!cameraFactsValid(truth.state()))
    {
        out.offline = true;
        return;
    }

    out.mode = shownMode(truth);
    out.capturing = truth.capturing();
    out.recording = truth.state() == CameraTruthState::Rec;
    out.recordingSeconds = truth.recordingSeconds().valid ? truth.recordingSeconds().value : 0;

    if (truth.recStop())
        out.warnings |= osdWarningBit(OsdWarning::RecStop);
    if (truth.storage().valid)
    {
        const CameraStorage s = truth.storage().value;
        if (s == CameraStorage::Removed || s == CameraStorage::Error)
            out.warnings |= osdWarningBit(OsdWarning::CamErr);
        if (s == CameraStorage::Full)
            out.warnings |= osdWarningBit(OsdWarning::CardFull);
    }
    if (truth.batteryPercent().valid)
    {
        out.batteryValid = true;
        out.batteryPercent = truth.batteryPercent().value;
    }

    out.capacity = cameraCapacity(truth);
}
