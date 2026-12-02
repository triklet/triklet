#pragma once

#include <stddef.h>
#include <stdint.h>

class AsyncWebServerRequest;

// The page's requests, as free functions WifiPage declares and the composition
// implements. WifiPage carries them; what a path means is the composition's.
// WifiPageForms.h implements the two that answer a posted form.

struct WifiField
{
    const char *name;
    const char *value;
    bool posted;
};

// A POST on the server task, read in place while its route runs.
class WifiRequest
{
public:
    explicit WifiRequest(AsyncWebServerRequest *request)
        : request_(request), held_(false) {}

    size_t count() const;
    WifiField field(size_t i) const;

    // Hold the request open for the publishing task's answer (one operation
    // at a time); false when one is already held. Taken before the request
    // is posted, so that task finds it when the request arrives.
    bool hold();
    bool held() const { return held_; }

private:
    AsyncWebServerRequest *request_;
    bool held_;
};

static const size_t kWifiAnswerBytes = 192;

struct WifiAnswer
{
    uint16_t code;
    char body[kWifiAnswerBytes];
};

enum class WifiPost : uint8_t
{
    Answered,
    Held
};

// Server task. A route answers now, or has held its request and leaves the
// answer to wifiTakeAnswer(); a hold it took and did not keep is given back.
// Any order: the longest path that takes a request has it.
struct WifiRoute
{
    const char *path;
    WifiPost (*post)(WifiRequest &request, WifiAnswer &answer);
};

extern const WifiRoute kWifiRoutes[];
extern const size_t kWifiRouteCount;

// Server task: /api/status, allocated with malloc for the server to free once
// sent, or nullptr and the answer that says why.
char *wifiStatusJson(uint16_t &len, WifiAnswer &error);

// Server task: the answer to a request made while one is held (409, one
// operation at a time, refused visibly and never queued). Always Answered.
WifiPost wifiBusy(WifiAnswer &answer);

// Server task: `answer` as the response to `request`.
void wifiSend(AsyncWebServerRequest *request, const WifiAnswer &answer);

// The publishing task (the one that calls wifiPageUpdate()).
bool wifiTakeAnswer(WifiAnswer &answer);
const char *wifiPublished(uint16_t &len, uint32_t &seq);
