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

static_assert(kUpdateJsonBytes <= kWifiAnswerBytes, "an update answer fits");

namespace
{

WifiPost okAnswer(WifiAnswer &a)
{
    writeAnswerJson(true, nullptr, a.body, sizeof a.body);
    a.code = 200;
    return WifiPost::Answered;
}

WifiPost identifyRefresh(WifiRequest &, WifiAnswer &a)
{
    setupNoteIdentifyLease(millis());
    return okAnswer(a);
}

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
    {"/api/controls", wifiPostForm<ControlsForm>},
    {"/api/discovery/start", wifiPostKind<SetupRequest::Kind::DiscoveryStart>},
    {"/api/discovery/close", wifiPostKind<SetupRequest::Kind::DiscoveryClose>},
    {"/api/pair", wifiPostForm<PairForm>},
    {"/api/identify/start", wifiPostForm<IdentifyForm>},
    {"/api/identify/refresh", identifyRefresh},
    {"/api/identify/cancel", wifiPostKind<SetupRequest::Kind::IdentifyCancel>},
    {"/api/cameras/remove", wifiPostForm<RemoveForm>},
    {"/api/cameras", wifiPostForm<CamerasForm>},
    {"/api/config", wifiPostForm<ConfigForm>},
    {"/api/factory-reset", wifiPostKind<SetupRequest::Kind::FactoryReset>},
    {"/api/update/confirm", updateConfirm},
    {"/api/update/cancel", updateCancel},
};
const size_t kWifiRouteCount = sizeof kWifiRoutes / sizeof kWifiRoutes[0];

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

bool wifiPostRequest(const SetupRequest &req)
{
    return setupStageReceive(req);
}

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

WifiDocument wifiDocument()
{
    const SetupDocument d = setupDocument();
    return {d.length, d.seq, d.generation, d.why};
}

uint16_t wifiDocumentRead(uint32_t generation, uint16_t from, char *out, uint16_t cap)
{
    return setupDocumentRead(generation, from, out, cap);
}

void wifiDocumentHold(bool held)
{
    setupDocumentHold(held);
}
