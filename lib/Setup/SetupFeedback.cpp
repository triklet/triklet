#include "SetupFeedback.h"

namespace
{

// The rejection's NoFc is SETUP:NOFC, no FC answered where the authority
// required one, and it covers an identified FC gone silent. The entry
// record's NoFc is narrower, no FC identified this run.
OsdSetupRejection token(SetupRejection r)
{
    switch (r)
    {
    case SetupRejection::Armed:
        return OsdSetupRejection::Armed;
    case SetupRejection::NoFc:
        return OsdSetupRejection::NoFc;
    case SetupRejection::Late:
        return OsdSetupRejection::Late;
    }
    return OsdSetupRejection::Late;
}

} // namespace

void SetupFeedback::outcome(const SetupOutcome &o, uint32_t now)
{
    showing_ = !o.accepted;
    token_ = token(o.reason);
    since_ = now;
}

bool SetupFeedback::show(uint8_t pumps, uint32_t now, OsdElements &out)
{
    if (showing_ && now - since_ >= kRejectionShowMs)
    {
        showing_ = false;
    }
    if (pumps > 0)
    {
        osdFormatGestureProgress(pumps, out);
        return true;
    }
    if (showing_)
    {
        osdFormatSetupRejection(token_, out);
        return true;
    }
    return false;
}
