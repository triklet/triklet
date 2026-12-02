#include <Arduino.h>

#include "CamerasForm.h"
#include "ControlsForm.h"
#include "JsonOut.h"
#include "SetupForms.h"
#include "SetupPage.h"
#include "SnapshotJson.h"
#include "WifiPageForms.h"
#include "WifiRoutes.h"
#include "configService.h"
#include "firmwareUpdate.h"
#include "setupService.h"

// The page's routes over platform/Wifi: the form each path takes
// (WifiPageForms.h), the Setup stage as where its request goes, and the
// answers that are not a form's.

static_assert(kUpdateJsonBytes <= kWifiAnswerBytes, "an update answer fits");

namespace
{

WifiPost okAnswer(WifiAnswer &a)
{
    writeAnswerJson(true, nullptr, a.body, sizeof a.body);
    a.code = 200;
    return WifiPost::Answered;
}

// The Identify lease's refresh: answered here and now. It is the one POST the
// page makes that is not an operation, so it holds no request open.
WifiPost identifyRefresh(WifiRequest &, WifiAnswer &a)
{
    setupNoteIdentifyLease(millis());
    return okAnswer(a);
}

// Every answer about the update is its state, the same object the snapshot
// carries.
void updateAnswer(WifiAnswer &a)
{
    const UpdateStatus s = firmwareUploadStatus();
    a.code = s.state == UpdateState::Failed ? 422 : 200;
    if (writeUpdateJson(s, a.body, sizeof a.body) == 0)
    {
        JsonOut j(a.body, sizeof a.body);
        j.beginObject();
        j.endObject();
    }
}

// The target warning's two answers.
WifiPost updateConfirm(WifiRequest &, WifiAnswer &a)
{
    firmwareUpdateConfirm();
    updateAnswer(a);
    return WifiPost::Answered;
}

WifiPost updateCancel(WifiRequest &, WifiAnswer &a)
{
    firmwareUpdateCancel();
    updateAnswer(a);
    return WifiPost::Answered;
}

} // namespace

const WifiRoute kWifiRoutes[] = {
    // The Controls tab's Save Changes. An unsaved edit is the
    // page's alone and reaches no route: the controls follow the saved
    // configuration until this commits.
    {"/api/controls", wifiPostForm<ControlsForm>},
    // The Pair sheet: open starts the scan, close discards it, a
    // choice names the candidate by the id the snapshot gave it. Each is
    // applied and answered like a Save, so a refusal comes back with its reason.
    {"/api/discovery/start", wifiPostKind<SetupRequest::Kind::DiscoveryStart>},
    {"/api/discovery/close", wifiPostKind<SetupRequest::Kind::DiscoveryClose>},
    {"/api/pair", wifiPostForm<PairForm>},
    // The Identify Channel operation, naming the card that asked. Cancel is
    // the explicit abandonment and names no action: the session owns one
    // operation, so there is nothing to address.
    {"/api/identify/start", wifiPostForm<IdentifyForm>},
    {"/api/identify/refresh", identifyRefresh},
    {"/api/identify/cancel", wifiPostKind<SetupRequest::Kind::IdentifyCancel>},
    // The Cameras tab's Save Changes, and Remove Camera on one card, the page
    // having asked for confirmation.
    {"/api/cameras/remove", wifiPostForm<RemoveForm>},
    {"/api/cameras", wifiPostForm<CamerasForm>},
    // The Config tab's Save Changes. A field that
    // does not decode is refused rather than read as either value.
    {"/api/config", wifiPostForm<ConfigForm>},
    // Factory Reset: the Config tab's confirmed action and
    // the only request that performs it or any part of it.
    {"/api/factory-reset", wifiPostKind<SetupRequest::Kind::FactoryReset>},
    {"/api/update/confirm", updateConfirm},
    {"/api/update/cancel", updateCancel},
};
const size_t kWifiRouteCount = sizeof kWifiRoutes / sizeof kWifiRoutes[0];

char *wifiStatusJson(uint16_t &len, WifiAnswer &error)
{
    RouteError why;
    char *const json = setupStatusCopy(len, why);
    if (json == nullptr)
    {
        wifiErrorAnswer(error, 503, why);
    }
    return json;
}

bool wifiUploadBegin()
{
    return firmwareUploadBegin();
}

void wifiUploadData(const uint8_t *data, size_t len)
{
    firmwareUploadData(data, len);
}

void wifiUploadInterrupted()
{
    firmwareUploadInterrupted();
}

void wifiUploadEnd(WifiAnswer &a)
{
    firmwareUploadEnd();
    updateAnswer(a);
}

// To the Setup stage's next pass. The request was held first, so the stage's
// slot is free; its refusal is the backstop for a host without the hold.
bool wifiPostRequest(const SetupRequest &req)
{
    return setupStageReceive(req);
}

// On the loop task, each tick: the held request's reply once the loop has
// applied it.
bool wifiTakeReply(SetupReply &rep)
{
    return setupTakeReply(rep);
}

const char *wifiApName()
{
    return configDocument().bridge.setupSsid;
}

void wifiApUp(const char *ssid, const char *ip)
{
    setupNoteAp(ssid, ip);
}

void wifiApFailed()
{
    setupNoteApFailed();
}

const char *wifiPublished(uint16_t &len, uint32_t &seq)
{
    return setupPublishedJson(len, seq);
}
