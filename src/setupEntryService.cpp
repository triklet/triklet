#include "setupEntryService.h"

#include "FcStage.h"
#include "SetupFeedback.h"
#include "StickGesture.h"
#include "bridgeState.h"
#include "fcLinkService.h"

namespace
{

SetupEntry gEntry;
StickGesture gGesture;
SetupFeedback gFeedback;

} // namespace

void setupEntryBegin(uint32_t now)
{
    gEntry.begin(now);
}

bool requestSetupEntry(SetupAuthority a, uint32_t now)
{
    return gEntry.capture(a, now);
}

void setupEntryUpdate(uint32_t now)
{
    ArmedReading r;
    if (fcLinkTakeArmedReading(r))
    {
        gEntry.reading(r, fcStageLink().everIdentified(), now);
    }

    // The window's close judges the gesture as the last pass left it: one in
    // progress is shown LATE.
    gEntry.update(now, fcStageLink().everIdentified(), gGesture.inProgress());

    // Fed only while a request could still be taken, so a gesture
    // begun after the window is never seen.
    if (gEntry.gestureMayRun())
    {
        ControlSample s;
        if (fcStagePassSample(s))
        {
            gGesture.sample(s, now);
        }
        else
        {
            gGesture.tick(now);
        }
        if (gGesture.takeRecognised())
        {
            requestSetupEntry(SetupAuthority::TransmitterGesture, now);
        }
    }
    else
    {
        gGesture.abandon();
    }

    uint32_t deadline = 0;
    if (gEntry.takeReadingRequest(deadline))
    {
        fcLinkRequestArmedReading(deadline);
    }

    SetupOutcome o;
    if (gEntry.takeOutcome(o))
    {
        gFeedback.outcome(o, now);
        if (o.accepted)
        {
            bridgeEnterSetup();
        }
    }
}

bool setupEntryRecord(EntryRecord &out)
{
    return gEntry.record(out);
}

bool setupEntryEligible()
{
    return gEntry.gestureMayRun();
}

bool setupEntryShow(uint32_t now, OsdElements &out)
{
    return gFeedback.show(gGesture.progress(), now, out);
}
