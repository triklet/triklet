#pragma once

#include <stddef.h>
#include <stdint.h>

class AsyncWebServer;
class AsyncWebServerRequest;

// A page asset, gzipped in flash and sent from there.
struct WifiPageAsset
{
    const char *path;
    const char *type;
    const uint8_t *gz;
    size_t len;
};

// The heap an asset is served from: below either figure the page is told to
// retry rather than started. 0 skips a test. The page's files are sent one at
// a time, a caller's among them; one that arrives behind another waits its
// turn, and the test is made when the turn comes.
struct WifiPageGuard
{
    uint32_t minFreeHeap;
    uint32_t minLargestBlock;
};

// Registers the assets, /favicon.ico, /api/status, every route in kWifiRoutes
// and the status stream at /events on `server`. Once, on the task that starts
// the server, before it begins serving. The server tries handlers in the order
// they were added and a path also takes its "/"-extensions, so a caller's own
// route that is a prefix of one of these is registered after this call.
void wifiPageRegister(AsyncWebServer &server, const WifiPageAsset *assets, size_t count, WifiPageGuard guard);

// The server task: sends a caller's own file (gzipped, in flash for as long as
// the server runs) in the page files' turn. It is never refused: a file a page
// asked for cannot be retried. After wifiPageRegister().
void wifiPageSendAsset(AsyncWebServerRequest *r, const WifiPageAsset &asset);

// The publishing task, each pass: answers the held request, starts the next
// page file waiting its turn, and sends the newest publication to the stream.
void wifiPageUpdate();

// What the page's responses hold now: the responses open, their bytes written
// and not yet acked, the stream clients and the files waiting their turn. Any
// task.
struct WifiPageLoad
{
    uint32_t responses;
    uint32_t unacked;
    uint32_t streams;
    uint32_t waiting;
};
WifiPageLoad wifiPageLoad();

// Called on the server task after each response step and stream connect, and
// on the publishing task after each stream send; nullptr for none. Once,
// before the server begins serving.
void wifiPageObserve(void (*observer)());

// Called on the server task when the newest stream's client has gone the
// stream's ack timeout without an ack, or has left a frame undrained as long,
// after its connection is reset. Such a station may still be associated,
// holding the radio driver's buffers for it until the access point ages it
// out. nullptr for none. Once, before the server begins serving.
void wifiPageOnStreamLost(void (*lost)());
