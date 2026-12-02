#include "OsdCompose.h"

#include "CameraTruth.h"
#include "TextCopy.h"

void osdCompose(const OsdComposeInputs &in, OsdElements &out)
{
    switch (in.mode)
    {
    case OsdViewMode::Boot:
        // The pump never passes Boot (bridgeEnterRun() runs in setup()), so
        // this arm deliberately decides nothing: a view invented here would
        // become behaviour the first time Boot gained pumped time.
        out = OsdElements();
        return;

    case OsdViewMode::Setup:
    case OsdViewMode::Run:
        // SETUP shows exactly what RUN does, so a
        // press can be seen working from the goggles, except the feedback:
        // in SETUP every authority's window has closed. A bind's deliberate
        // disconnect is never composed as OFFLINE on the wire: the writer
        // sends nothing while it runs (the FC stage turns the send
        // preference off for the bind).
        //
        // The Setup-entry rejection indication and the gesture's progress take
        // both elements when the feedback has something to say; otherwise the
        // camera's own view shows. Which of the two is SetupFeedback's
        // decision, not made again here.
        if (in.mode == OsdViewMode::Run && in.feedbackShows)
        {
            out = in.feedback;
            return;
        }
        // Blank, with the slots still owned, so an FC-side save persists
        // nothing the last enabled session wrote. Whether anything is
        // written at all is the OSD send preference's.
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

// An unreported mode is handled as Other: a camera in any other mode and one
// with no confirmed state are one case, and no value a camera has not
// reported is shown as confirmed. Video would show VID READY for a camera that
// had said nothing yet.
//
// Tracked<CameraMode> is partial and OsdView::mode is total, so the fallback
// stays at this boundary and is not pushed into the truth: changeModeDecision,
// derive() and the Status tab's JSON distinguish unknown from Other on purpose,
// and the OSD's closed three-token vocabulary has no "not reported".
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

    // The collapse. These are exactly the states cameraFactsValid()
    // rejects, the one predicate every consumer shares.
    if (!cameraFactsValid(truth.state()))
    {
        out.offline = true;
        return;
    }

    out.mode = shownMode(truth);
    // The capture transient. derive() drops the latch on exactly the states
    // returned on above, so the token is honest here.
    out.capturing = truth.capturing();
    out.recording = truth.state() == CameraTruthState::Rec;
    out.recordingSeconds = truth.recordingSeconds().valid ? truth.recordingSeconds().value : 0;

    // The warnings, most severe first, each gated on its field being valid.
    // BAT LOW and CARD LOW are the camera's own reports; no driver decodes
    // one, so neither is raised.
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
