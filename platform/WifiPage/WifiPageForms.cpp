#include "WifiPageForms.h"

WifiPost wifiErrorAnswer(WifiAnswer &a, uint16_t code, RouteError error)
{
    writeAnswerJson(false, routeErrorName(error), a.body, sizeof a.body);
    a.code = code;
    return WifiPost::Answered;
}

WifiPost wifiBusy(WifiAnswer &a)
{
    return wifiErrorAnswer(a, 409, RouteError::Busy);
}

WifiPost wifiHoldAndPost(WifiRequest &r, const SetupRequest &req, WifiAnswer &a)
{
    if (!r.hold() || !wifiPostRequest(req))
    {
        return wifiBusy(a);
    }
    return WifiPost::Held;
}

bool wifiTakeAnswer(WifiAnswer &a)
{
    SetupReply rep;
    if (!wifiTakeReply(rep))
    {
        return false;
    }
    a.code = rep.ok() ? 200 : 422;
    if (writeReplyJson(rep, a.body, sizeof a.body) == 0)
    {
        writeAnswerJson(false, nullptr, a.body, sizeof a.body);
    }
    return true;
}
