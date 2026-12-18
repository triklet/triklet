#include "WifiPortal.h"

#include <Arduino.h>
#include <DNSServer.h>
#include <ESPAsyncWebServer.h>
#include <WiFi.h>
#include <esp_wifi.h>

#include "WifiPage.h"
#include "WifiRoutes.h"
#include "generated/target.h"
#include "generated/web_assets.h"

namespace
{
const IPAddress kApAddress(10, 0, 0, 1);
const IPAddress kApNetmask(255, 255, 255, 0);
const uint16_t kDnsPort = 53;

const WifiPageGuard kAssetGuard = {32768, 0};

const WifiPageAsset kAssets[] = {
    {"/", "text/html", kWebIndexHtmlGz, kWebIndexHtmlGzLen},
    {"/licence", "text/plain; charset=utf-8", kWebLicenceTxtGz, kWebLicenceTxtGzLen},
};

DNSServer gDns;
AsyncWebServer gServer(80);

bool gRaised = false;
char gIp[16];
char gPortalUrl[32];

void busy(AsyncWebServerRequest *r)
{
    WifiAnswer a;
    wifiBusy(a);
    wifiSend(r, a);
}

AsyncWebServerRequest *gUpload = nullptr;

void handleUploadData(AsyncWebServerRequest *r, const String &, size_t index, uint8_t *data, size_t len, bool)
{
    if (index == 0 && gUpload == nullptr && wifiUploadBegin())
    {
        gUpload = r;
        r->onDisconnect([r]() {
            if (gUpload == r)
            {
                wifiUploadInterrupted();
                gUpload = nullptr;
            }
        });
    }
    if (r == gUpload)
    {
        wifiUploadData(data, len);
    }
}

void handleUploadDone(AsyncWebServerRequest *r)
{
    if (!wifiPageTake(r))
    {
        return;
    }
    if (r != gUpload)
    {
        busy(r);
        return;
    }
    gUpload = nullptr;
    WifiAnswer a;
    wifiUploadEnd(a);
    wifiSend(r, a);
}

bool raise()
{
    WiFi.persistent(false);
    if (!WiFi.mode(WIFI_AP) || !WiFi.softAPConfig(kApAddress, kApAddress, kApNetmask) ||
        !WiFi.softAP(wifiApName()))
    {
        return false;
    }
    WiFi.setTxPower(static_cast<wifi_power_t>(CB_WIFI_TX_POWER_QDBM));
    esp_wifi_set_bandwidth(WIFI_IF_AP, WIFI_BW_HT20);

    const IPAddress ip = WiFi.softAPIP();
    snprintf(gIp, sizeof gIp, "%u.%u.%u.%u", (unsigned)ip[0], (unsigned)ip[1], (unsigned)ip[2], (unsigned)ip[3]);
    snprintf(gPortalUrl, sizeof gPortalUrl, "http://%s/", gIp);
    wifiApUp(WiFi.softAPSSID().c_str(), gIp);
    gDns.setErrorReplyCode(DNSReplyCode::NoError);
    const bool dns = gDns.start(kDnsPort, "*", ip);
    wifiPageRegister(gServer, kAssets, sizeof kAssets / sizeof kAssets[0], kAssetGuard);
    gServer.on("/api/update", HTTP_POST, handleUploadDone, handleUploadData);
    gServer.onNotFound([](AsyncWebServerRequest *r) {
        if (wifiPageTake(r))
        {
            r->redirect(gPortalUrl);
        }
    });

    gServer.begin();
    return dns;
}

} // namespace

void wifiUpdate()
{
    if (!gRaised)
    {
        gRaised = true;
        if (!raise())
        {
            wifiApFailed();
        }
    }
    gDns.processNextRequest();
    wifiPageUpdate();
}
