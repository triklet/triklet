#include "WifiPage.h"

#include <Arduino.h>
#include <ESPAsyncWebServer.h>
#include <lwip/opt.h>

#include <algorithm>
#include <memory>

#include "PageAdmission.h"
#include "PagePaths.h"
#include "StreamDrain.h"

#include "RtosLock.h"
#include "RtosQueue.h"
#include "RtosWord.h"
#include "WifiPageRoutes.h"

namespace
{

const char kBusyHtml[] = "<!doctype html><meta http-equiv=\"refresh\" content=\"1\"><p>Busy, retrying&hellip;</p>";

AsyncEventSource gEvents("/events");
WifiPageGuard gGuard = {0, 0};

// The publication the stream has had. Each is sent once, and a new stream is
// sent the current one at once, since the page takes its first snapshot from
// the stream: a connect sets 0, which no publication has.
RtosWord<uint32_t> gSentSeq(0);

// What the page's responses hold, for the bench; the server task writes it.
RtosWord<uint32_t> gResponses(0);
RtosWord<uint32_t> gUnacked(0);
void (*gObserver)() = nullptr;
void (*gStreamLost)() = nullptr;

void observe()
{
    if (gObserver != nullptr)
    {
        gObserver();
    }
}

// One stream client, the newest. streamTick() sends only when every client has
// drained, so an abandoned tab would hold frames back from the page in use. A
// new connection tells the older one why it is ending (so it does not reconnect
// and take the stream back) and gives it kSupersededAckMs to go. Server task
// only.
AsyncEventSourceClient *gStreamClient = nullptr;

// A client that times out is aborted, not closed: a FIN to a station that has
// gone queues behind undeliverable frames, and lwIP keeps the connection in
// FIN_WAIT_1 (about 4 KB per walk-away join, none freed in 12 minutes). A reset
// frees them at once and still reaches the disconnect handler.
void abortOnTimeout(void *, AsyncClient *c, uint32_t)
{
    c->abort();
}

// The stream's timeout: reset like any other, and when it is the newest
// stream's, tell the caller its station has stopped answering. A superseded
// stream's timeout is not that: its station has opened the newer one.
void streamTimeout(void *, AsyncClient *c, uint32_t)
{
    const bool current = gStreamClient != nullptr && gStreamClient->client() == c;
    c->abort();
    if (current && gStreamLost != nullptr)
    {
        gStreamLost();
    }
}

// Each stream's drain watch, which its poll runs. Server task only.
struct DrainWatch
{
    AsyncEventSourceClient *client; // nullptr: the slot is free
    StreamDrain drain;
};

// The newest stream and those it superseded that have yet to go. A stream
// that finds no slot keeps AsyncTCP's timeout alone.
const size_t kDrainWatchMax = 4;
DrainWatch gDrainWatch[kDrainWatchMax] = {};

DrainWatch *drainWatchOf(const AsyncEventSourceClient *c)
{
    for (DrainWatch &w : gDrainWatch)
    {
        if (w.client == c)
        {
            return &w;
        }
    }
    return nullptr;
}

// Replaces the library's poll callback, and runs it first: it writes the
// queue. This relies on the library setting that callback once, when the
// client is made, before onConnect.
void streamPoll(void *arg, AsyncClient *c)
{
    DrainWatch &w = *static_cast<DrainWatch *>(arg);
    w.client->_onPoll();
    if (w.drain.poll(millis(), w.client->packetsWaiting()))
    {
        streamTimeout(nullptr, c, 0);
    }
}

// A new stream: AsyncTCP's ack timeout and, given a slot, the drain watch.
void watchDrain(AsyncEventSourceClient *c)
{
    c->client()->setAckTimeout(kSseAckTimeoutMs);
    DrainWatch *const w = drainWatchOf(nullptr);
    if (w == nullptr)
    {
        return;
    }
    w->client = c;
    w->drain.open(millis());
    c->client()->onPoll(streamPoll, w);
}

// A superseded stream: both take the shorter limit from its notice.
void supersedeDrain(AsyncEventSourceClient *c)
{
    c->client()->setAckTimeout(kSupersededAckMs);
    if (DrainWatch *const w = drainWatchOf(c))
    {
        w->drain.supersede(millis());
    }
}

// Every response the page sends, for the same reason: the server's own
// timeout closes a request gracefully. Set on the server task, before the
// response: a held request is answered from the publishing task.
void resetOnTimeout(AsyncWebServerRequest *r)
{
    r->client()->onTimeout(abortOnTimeout);
}

// The one POST held open for the publishing task's reply (one operation at a
// time: a second is refused busy). gFree holds one token while no POST is
// open: the server task takes it and writes gPending before the request is
// posted, the publishing task answers and returns it. The queues order
// every use of gPending.
AsyncWebServerRequestPtr gPending;
RtosQueue<uint8_t, 1> gFree;

void release()
{
    gPending.reset();
    (void)gFree.send(0); // the server held the one token, so the queue had room
}

bool heapShort()
{
    if (gGuard.minFreeHeap != 0 && ESP.getFreeHeap() < gGuard.minFreeHeap)
    {
        return true;
    }
    return gGuard.minLargestBlock != 0 && ESP.getMaxAllocHeap() < gGuard.minLargestBlock;
}

// The page files' turns (PageAdmission.h). The server task admits a request
// and queues one that must wait; the publishing task starts the next once the
// body in flight has ended. Both under gTurnLock.
const size_t kWaitingMax = 6;

struct Waiting
{
    AsyncWebServerRequestPtr request;
    WifiPageAsset asset;
    bool pageOwn;
};

RtosLock gTurnLock;
Waiting gWaiting[kWaitingMax]; // a ring of gWaitingCount from gWaitingHead
size_t gWaitingHead = 0;
// Written under gTurnLock; wifiPageLoad() and startNext()'s idle test read it
// without.
RtosWord<uint32_t> gWaitingCount(0);
size_t gInFlight = 0; // bodies sent and not yet ended

void endTurn()
{
    RtosLock::Held held(gTurnLock);
    gInFlight--;
}

// What one response may have written and not had acked: two segments. lwIP
// copies what it is given (LWIP_NETIF_TX_SINGLE_PBUF) and the Wi-Fi driver
// copies it again to send, so each byte written ahead of the acks is held
// twice; the socket's own limit (TCP_SND_BUF, 5760 B) would let a response
// hold four segments.
const size_t kUnackedMax = 2 * TCP_MSS;

static_assert(ASYNCWEBSERVER_VERSION_NUM == ASYNCWEBSERVER_VERSION_VAL(3, 8, 1),
              "InPlaceResponse and the stream's client hooks use the server's internals: "
              "re-read them against the new version before moving the pin");

// A body the response does not own (flash, or the request's own buffer),
// handed to the socket in place, after the head. ESPAsyncWebServer's response
// for a byte pointer copies each window, up to the socket's free space, into a
// heap block before lwIP copies it; this one needs no such block. It drives
// the response state the server's own responses do. A body in the
// request's buffer is freed once all of it is written: lwIP has its copy.
class InPlaceResponse : public AsyncWebServerResponse
{
public:
    // `turn`: the body holds the page files' turn until the response ends.
    InPlaceResponse(int code, const char *type, const uint8_t *body, size_t len, bool turn = false)
        : body_(body), turn_(turn)
    {
        _code = code;
        _contentType = type;
        _contentLength = len;
        gResponses.set(gResponses.get() + 1);
    }

    ~InPlaceResponse() override
    {
        gUnacked.set(gUnacked.get() - unacked());
        gResponses.set(gResponses.get() - 1);
        if (turn_)
        {
            endTurn();
        }
    }

    bool _sourceValid() const override { return true; }

    void _respond(AsyncWebServerRequest *r) override
    {
        addHeader("Connection", "close", false);
        _assembleHead(head_, r->version());
        _headers.clear(); // all in head_ now
        _state = RESPONSE_CONTENT;
        (void)_ack(r, 0, 0);
    }

    // On each ack and poll: the head and then the body, as far as the socket
    // has room and kUnackedMax allows, until all is written; then done once
    // all is acked.
    size_t _ack(AsyncWebServerRequest *r, size_t len, uint32_t) override
    {
        const size_t before = unacked();
        _ackedLength += len;
        const size_t added = write(r);
        const size_t after = unacked();
        if (after != before)
        {
            gUnacked.set(gUnacked.get() + (after - before)); // wraps for a net ack
        }
        if (_state == RESPONSE_WAIT_ACK && _ackedLength >= _writtenLength)
        {
            _state = RESPONSE_END;
        }
        observe();
        return added;
    }

private:
    size_t unacked() const { return _writtenLength - std::min(_ackedLength, _writtenLength); }

    size_t write(AsyncWebServerRequest *r)
    {
        if (_state != RESPONSE_CONTENT)
        {
            return 0;
        }
        AsyncClient *const c = r->client();
        const size_t start = _writtenLength;
        const size_t total = _headLength + _contentLength;
        const size_t room = kUnackedMax - std::min(unacked(), kUnackedMax);
        const size_t end = std::min(total, _writtenLength + room);
        const size_t headEnd = std::min(end, _headLength);
        if (_writtenLength < headEnd)
        {
            _writtenLength += c->add(head_.c_str() + _writtenLength, headEnd - _writtenLength);
        }
        if (_writtenLength >= _headLength && _writtenLength < end)
        {
            const size_t sent = _writtenLength - _headLength;
            _writtenLength += c->add((const char *)body_ + sent, end - _writtenLength);
        }
        if (_writtenLength == total)
        {
            _state = RESPONSE_WAIT_ACK;
            head_ = String();
            if (r->_tempObject == body_)
            {
                free(r->_tempObject);
                r->_tempObject = nullptr;
            }
        }
        const size_t added = _writtenLength - start;
        if (added != 0)
        {
            (void)c->send(); // what lwIP has taken goes out later if not now
        }
        return added;
    }

    const uint8_t *body_;
    const bool turn_;
    String head_;
};

void sendBusy(AsyncWebServerRequest *r)
{
    r->send(new InPlaceResponse(503, "text/html", (const uint8_t *)kBusyHtml, sizeof kBusyHtml - 1));
}

// The page's own files are not cached, so a reload takes the image's; a
// caller's go as the caller's server sends them.
void sendBody(AsyncWebServerRequest *r, const WifiPageAsset &asset, bool pageOwn)
{
    AsyncWebServerResponse *resp = new InPlaceResponse(200, asset.type, asset.gz, asset.len, true);
    resp->addHeader("Content-Encoding", "gzip");
    if (pageOwn)
    {
        resp->addHeader("Cache-Control", "no-cache");
    }
    r->send(resp);
}

// Server task. A page's own file may be told the page is busy; a caller's
// cannot be retried, so it is not.
void sendAsset(AsyncWebServerRequest *r, const WifiPageAsset &asset, bool pageOwn)
{
    resetOnTimeout(r);
    PageAdmit admit;
    {
        RtosLock::Held held(gTurnLock);
        const size_t waiting = gWaitingCount.get();
        const bool ahead = gInFlight != 0 || waiting != 0;
        // The heap is walked only where its answer is used.
        admit = pageAdmit(ahead, waiting, kWaitingMax, !ahead && pageOwn && heapShort(), pageOwn);
        if (admit == PageAdmit::Wait)
        {
            // sendBody reads no path, and a caller's points into the request.
            gWaiting[(gWaitingHead + waiting) % kWaitingMax] = {r->pause(), {nullptr, asset.type, asset.gz, asset.len}, pageOwn};
            gWaitingCount.set((uint32_t)(waiting + 1));
        }
        else if (admit == PageAdmit::Send)
        {
            gInFlight++;
        }
    }
    if (admit == PageAdmit::Send)
    {
        sendBody(r, asset, pageOwn);
    }
    else if (admit == PageAdmit::Busy)
    {
        sendBusy(r);
    }
}

// Publishing task: once no body is in flight, the next waiting request whose
// client is still there gets its turn, and the guard's test then.
void startNext()
{
    while (gWaitingCount.get() != 0)
    {
        Waiting next;
        {
            RtosLock::Held held(gTurnLock);
            const size_t waiting = gWaitingCount.get();
            if (gInFlight != 0 || waiting == 0)
            {
                return;
            }
            next = std::move(gWaiting[gWaitingHead]);
            gWaitingHead = (gWaitingHead + 1) % kWaitingMax;
            gWaitingCount.set((uint32_t)(waiting - 1));
            gInFlight++; // held while this one is decided
        }
        std::shared_ptr<AsyncWebServerRequest> r = next.request.lock();
        if (r == nullptr)
        {
            endTurn();
            continue;
        }
        if (next.pageOwn && heapShort())
        {
            endTurn();
            sendBusy(r.get());
            continue;
        }
        sendBody(r.get(), next.asset, next.pageOwn);
        return;
    }
}

// The buffer is the request's own (_tempObject), so the publishing task never
// waits on a client; the response frees it once lwIP holds all of it.
void handleStatus(AsyncWebServerRequest *r)
{
    resetOnTimeout(r);
    uint16_t n = 0;
    WifiAnswer error;
    char *const json = wifiStatusJson(n, error);
    if (json == nullptr)
    {
        wifiSend(r, error);
        return;
    }
    r->_tempObject = json;
    AsyncWebServerResponse *resp = new InPlaceResponse(200, "application/json", (const uint8_t *)json, n);
    resp->addHeader("Cache-Control", "no-cache");
    r->send(resp);
}

// A route answers now or holds the request for the publishing task. A hold it
// took and then answered over is given back.
void handlePost(AsyncWebServerRequest *r, const WifiRoute &route)
{
    resetOnTimeout(r);
    WifiRequest req(r);
    WifiAnswer a;
    if (route.post(req, a) == WifiPost::Held)
    {
        return;
    }
    if (req.held())
    {
        release();
    }
    wifiSend(r, a);
}

// A client that went away while the request was applied is not answered; what
// it asked for is not undone.
void answerPending()
{
    WifiAnswer a;
    if (!wifiTakeAnswer(a))
    {
        return;
    }
    if (std::shared_ptr<AsyncWebServerRequest> r = gPending.lock())
    {
        wifiSend(r.get(), a);
    }
    release();
}

// Send only when the previous frame has drained, and always the newest
// snapshot. The library's overflow discards the newest message, so a backlog
// serves stale data.
void streamTick()
{
    uint16_t len = 0;
    uint32_t seq = 0;
    const char *json = wifiPublished(len, seq);
    if (len == 0 || seq == gSentSeq.get() || gEvents.count() == 0 || gEvents.avgPacketsWaiting() != 0)
    {
        return;
    }
    // A stream that connects from here on is in the client list already, so
    // it has this frame or sets 0 again.
    gSentSeq.set(seq);
    gEvents.send(json, "status", millis());
    observe();
}

// Every path of the page's on one handler of the server's. The server keeps
// each path it is given as a handler of its own on the heap, with the path
// copied and three callbacks beside it; the page's paths are tables in flash
// already, and this reads them there.
class PageHandler : public AsyncWebHandler
{
public:
    void assets(const WifiPageAsset *assets, size_t count)
    {
        assets_ = assets;
        assetCount_ = count;
    }

    bool canHandle(AsyncWebServerRequest *r) const override { return find(r).kind != Kind::None; }

    void handleRequest(AsyncWebServerRequest *r) override
    {
        const Found f = find(r);
        switch (f.kind)
        {
        case Kind::Route:
            handlePost(r, kWifiRoutes[f.index]);
            break;
        case Kind::Asset:
            sendAsset(r, assets_[f.index], true);
            break;
        case Kind::Favicon:
            r->send(204);
            break;
        case Kind::Status:
            handleStatus(r);
            break;
        case Kind::None:
            break;
        }
    }

    // The server reads a multipart form's fields only for a handler that says
    // it uses the request.
    bool isRequestHandlerTrivial() const override { return false; }

private:
    enum class Kind : uint8_t
    {
        None,
        Route,
        Asset,
        Favicon,
        Status,
    };

    // What a request is for, and which entry of its table.
    struct Found
    {
        Kind kind;
        size_t index;
    };

    Found find(AsyncWebServerRequest *r) const
    {
        if (!r->isHTTP())
        {
            return {Kind::None, 0};
        }
        const char *const url = r->url().c_str();
        if (r->method() == HTTP_POST)
        {
            const size_t i = pagePathFind(kWifiRoutes, kWifiRouteCount, url);
            return {i != kWifiRouteCount ? Kind::Route : Kind::None, i};
        }
        if (r->method() != HTTP_GET)
        {
            return {Kind::None, 0};
        }
        const size_t i = pagePathFind(assets_, assetCount_, url);
        if (i != assetCount_)
        {
            return {Kind::Asset, i};
        }
        // Every browser asks; a captive portal would answer with the whole
        // page.
        if (pagePathTakes("/favicon.ico", url))
        {
            return {Kind::Favicon, 0};
        }
        if (pagePathTakes("/api/status", url))
        {
            return {Kind::Status, 0};
        }
        return {Kind::None, 0};
    }

    const WifiPageAsset *assets_ = nullptr;
    size_t assetCount_ = 0;
};

PageHandler gHandler;

} // namespace

size_t WifiRequest::count() const
{
    return request_->params();
}

WifiField WifiRequest::field(size_t i) const
{
    const AsyncWebParameter *p = request_->getParam(i);
    return {p->name().c_str(), p->value().c_str(), p->isPost()};
}

bool WifiRequest::hold()
{
    uint8_t token;
    if (!gFree.receive(token, 0))
    {
        return false;
    }
    gPending = request_->pause();
    held_ = true;
    return true;
}

void wifiSend(AsyncWebServerRequest *r, const WifiAnswer &a)
{
    r->send(a.code, "application/json", a.body);
}

void wifiPageRegister(AsyncWebServer &server, const WifiPageAsset *assets, size_t count, WifiPageGuard guard)
{
    gGuard = guard;
    gFree.begin();
    (void)gFree.send(0);

    gHandler.assets(assets, count);
    server.addHandler(&gHandler);

    gEvents.onConnect([](AsyncEventSourceClient *c) {
        c->client()->onTimeout(streamTimeout);
        watchDrain(c);
        AsyncEventSourceClient *const older = gStreamClient;
        gStreamClient = c;
        if (older != nullptr)
        {
            older->send("", "superseded");
            supersedeDrain(older);
        }
        gSentSeq.set(0);
        observe();
    });
    gEvents.onDisconnect([](AsyncEventSourceClient *c) {
        if (c == gStreamClient)
        {
            gStreamClient = nullptr;
        }
        if (DrainWatch *const w = drainWatchOf(c))
        {
            w->client = nullptr;
        }
    });
    server.addHandler(&gEvents);
}

void wifiPageSendAsset(AsyncWebServerRequest *r, const WifiPageAsset &asset)
{
    sendAsset(r, asset, false);
}

void wifiPageUpdate()
{
    answerPending();
    startNext();
    streamTick();
}

void wifiPageOnStreamLost(void (*lost)())
{
    gStreamLost = lost;
}

void wifiPageObserve(void (*observer)())
{
    gObserver = observer;
}

WifiPageLoad wifiPageLoad()
{
    return {gResponses.get(), gUnacked.get(), (uint32_t)gEvents.count(), gWaitingCount.get()};
}
