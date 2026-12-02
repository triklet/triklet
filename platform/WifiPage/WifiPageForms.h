#pragma once

#include <stddef.h>
#include <stdint.h>

#include "SetupRequest.h"
#include "WifiPageRoutes.h"

// The page's forms as routes: each decoded on the server task into a
// SetupRequest, handed to the task that applies it, and answered with that
// task's reply. WifiPage carries them between two functions the composition
// implements; wifiBusy() and wifiTakeAnswer() (WifiPageRoutes.h) are defined
// here over them.

// Server task. Never blocks; false when the applying task cannot take a
// request now, and the page is answered busy.
bool wifiPostRequest(const SetupRequest &request);

// The publishing task: true once, with the reply, when the posted request has
// been applied.
bool wifiTakeReply(SetupReply &reply);

// {"ok":false,"error":<error>} under `code`. Always Answered.
WifiPost wifiErrorAnswer(WifiAnswer &answer, uint16_t code, RouteError error);

// The request held, then `setup` posted. Held first, so the applying task
// finds the request when `setup` arrives; a hold or a post refused answers
// busy at once.
WifiPost wifiHoldAndPost(WifiRequest &request, const SetupRequest &setup, WifiAnswer &answer);

// A route whose body is a form, decoded from what it carries alone: complete,
// and the request it makes posted, or refused here without troubling the
// applying task.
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

// A route whose body carries nothing but its path.
template <SetupRequest::Kind kind>
WifiPost wifiPostKind(WifiRequest &r, WifiAnswer &a)
{
    SetupRequest req;
    req.kind = kind;
    return wifiHoldAndPost(r, req, a);
}
