#pragma once

#include <stddef.h>
#include <stdint.h>

#include "SetupRequest.h"

class AsyncWebServerRequest;

struct WifiField
{
    const char *name;
    const char *value;
    bool posted;
};

class WifiRequest
{
public:
    explicit WifiRequest(AsyncWebServerRequest *request)
        : request_(request), held_(false) {}

    size_t count() const;
    WifiField field(size_t i) const;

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

struct WifiRoute
{
    const char *path;
    WifiPost (*post)(WifiRequest &request, WifiAnswer &answer);
};

extern const WifiRoute kWifiRoutes[];
extern const size_t kWifiRouteCount;

WifiPost wifiBusy(WifiAnswer &answer);

void wifiSend(AsyncWebServerRequest *request, const WifiAnswer &answer);

bool wifiTakeAnswer(WifiAnswer &answer);

struct WifiDocument
{
    uint16_t length;
    uint32_t seq;
    uint32_t generation;
    RouteError why;
};
WifiDocument wifiDocument();

uint16_t wifiDocumentRead(uint32_t generation, uint16_t from, char *out, uint16_t cap);

void wifiDocumentHold(bool held);
