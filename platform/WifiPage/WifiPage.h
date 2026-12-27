#pragma once

#include <stddef.h>
#include <stdint.h>

class AsyncWebServer;
class AsyncWebServerRequest;

struct WifiPageAsset
{
    const char *path;
    const char *type;
    const uint8_t *gz;
    size_t len;
};

struct WifiPageGuard
{
    uint32_t minFreeHeap;
    uint32_t minLargestBlock;
};

void wifiPageRegister(AsyncWebServer &server, const WifiPageAsset *assets, size_t count, WifiPageGuard guard);

void wifiPageSendAsset(AsyncWebServerRequest *r, const WifiPageAsset &asset);

bool wifiPageTake(AsyncWebServerRequest *r);

void wifiPageUpdate();

void wifiPageClose();

bool wifiPageOpen();

struct WifiPageLoad
{
    uint32_t responses;
    uint32_t unacked;
    uint32_t streams;
    uint32_t waiting;
};
WifiPageLoad wifiPageLoad();

void wifiPageObserve(void (*observer)());

void wifiPageOnStreamLost(void (*lost)());
