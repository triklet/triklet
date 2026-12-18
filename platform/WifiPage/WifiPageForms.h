#pragma once

#include <stddef.h>
#include <stdint.h>

#include "SetupRequest.h"
#include "WifiPageRoutes.h"

bool wifiPostRequest(const SetupRequest &request);

bool wifiTakeReply(SetupReply &reply);

WifiPost wifiErrorAnswer(WifiAnswer &answer, uint16_t code, RouteError error);

WifiPost wifiHoldAndPost(WifiRequest &request, const SetupRequest &setup, WifiAnswer &answer);

template <typename Form>
WifiPost wifiPostForm(WifiRequest &r, WifiAnswer &a)
{
    Form form;
    for (size_t i = 0; i < r.count(); i++)
    {
        const WifiField f = r.field(i);
        if (!f.posted || !form.set(f.name, f.value))
        {
            return wifiErrorAnswer(a, 400, RouteError::BadField);
        }
    }
    if (!form.complete())
    {
        return wifiErrorAnswer(a, 400, RouteError::IncompleteForm);
    }
    SetupRequest req;
    form.into(req);
    return wifiHoldAndPost(r, req, a);
}

template <SetupRequest::Kind kind>
WifiPost wifiPostKind(WifiRequest &r, WifiAnswer &a)
{
    SetupRequest req;
    req.kind = kind;
    return wifiHoldAndPost(r, req, a);
}
