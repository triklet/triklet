#include "SetupFeedback.h"

namespace
{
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
