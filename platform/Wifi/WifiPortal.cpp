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

// A fixed address the documentation can print; the captive
// DNS answers every name with it.
const IPAddress kApAddress(10, 0, 0, 1);
const IPAddress kApNetmask(255, 255, 255, 0);
const uint16_t kDnsPort = 53;

// The free heap a page or asset is served from. On the Super Mini a station's
// arrival (captive-portal probes, the tab the system opens, a dead tab's
// stream) took the heap from about 50 KB to 5.5 KB. Below this the page is told
// to retry rather than started.
const WifiPageGuard kAssetGuard = {32768, 0};

const WifiPageAsset kAssets[] = {
    {"/", "text/html", kWebIndexHtmlGz, kWebIndexHtmlGzLen},
    // The licence text the About sheet shows, from the image.
    {"/licence", "text/plain; charset=utf-8", kWebLicenceTxtGz, kWebLicenceTxtGzLen},
};

DNSServer gDns;
AsyncWebServer gServer(80);

bool gRaised = false; // tried, whether or not it came up
char gIp[16];
char gPortalUrl[32];

// One operation at a time, refused visibly and never queued.
void busy(AsyncWebServerRequest *r)
{
    WifiAnswer a;
    wifiBusy(a);
    wifiSend(r, a);
}

// The firmware upload is the one exception to posted requests, after
// ExpressLRS's WebUploadDataHandler: no begin handshake, and the bytes go to
// the updater on this task as they arrive.

// The request whose bytes are being written; one update per session,
// any other upload is answered busy when it ends.
AsyncWebServerRequest *gUpload = nullptr;

void handleUploadData(AsyncWebServerRequest *r, const String &, size_t index, uint8_t *data, size_t len, bool)
{
    if (index == 0 && gUpload == nullptr && wifiUploadBegin())
    {
        gUpload = r;
        // A stopped transfer is known only by its connection ending;
        // after a completed one this finds the request no longer the upload.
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

// POST /api/update, once the whole body has arrived.
void handleUploadDone(AsyncWebServerRequest *r)
{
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

// False when the AP or its name server did not start.
bool raise()
{
    WiFi.persistent(false);
    // Open: the physical act inside the window is the credential.
    // No channel argument, as ExpressLRS raises it.
    if (!WiFi.mode(WIFI_AP) || !WiFi.softAPConfig(kApAddress, kApAddress, kApNetmask) ||
        !WiFi.softAP(wifiApName()))
    {
        return false;
    }
    // The target's power: upstream's 19.5 dBm, or the board's ceiling.
    // After softAP(): the core refuses it before the AP has started.
    WiFi.setTxPower(static_cast<wifi_power_t>(CB_WIFI_TX_POWER_QDBM));
    // 20 MHz, a quarter of the 2.4 GHz band rather than half. The core
    // defaults to HT40 and the Arduino layer wraps no setter, so
    // this is the IDF's call, made once the AP is up. One value for every
    // target, so not target data. The throughput lost is immaterial.
    esp_wifi_set_bandwidth(WIFI_IF_AP, WIFI_BW_HT20);

    const IPAddress ip = WiFi.softAPIP();
    snprintf(gIp, sizeof gIp, "%u.%u.%u.%u", (unsigned)ip[0], (unsigned)ip[1], (unsigned)ip[2], (unsigned)ip[3]);
    snprintf(gPortalUrl, sizeof gPortalUrl, "http://%s/", gIp);
    wifiApUp(WiFi.softAPSSID().c_str(), gIp);
    gDns.setErrorReplyCode(DNSReplyCode::NoError);
    // Without the name server the page still answers at its address.
    const bool dns = gDns.start(kDnsPort, "*", ip);
    wifiPageRegister(gServer, kAssets, sizeof kAssets / sizeof kAssets[0], kAssetGuard);
    // After the table, whose confirm and cancel extend its path.
    gServer.on("/api/update", HTTP_POST, handleUploadDone, handleUploadData);
    // The captive portal: any other name or path lands on the page. The
    // redirect names the address the stack gave us, not a literal.
    gServer.onNotFound([](AsyncWebServerRequest *r) { r->redirect(gPortalUrl); });

    gServer.begin();
    return dns;
}

} // namespace

void wifiUpdate()
{
    // One attempt: a failed start is reported, not retried every pass.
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
