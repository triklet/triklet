#include "WifiPage.h"

#include <Arduino.h>
#include <ESPAsyncWebServer.h>
#include <lwip/opt.h>

#include <new>
#include <string.h>

#include "FrameWrite.h"
#include "PageAdmission.h"
#include "PagePaths.h"
#include "ResponseShare.h"
#include "StreamDrain.h"
#include "StreamFrame.h"

#include "HeldRequest.h"
#include "RtosLock.h"
#include "RtosWord.h"
#include "WifiPageForms.h"
#include "WifiPageRoutes.h"

namespace
{

const char kBusyHtml[] = "<!doctype html><meta http-equiv=\"refresh\" content=\"1\"><p>Busy, retrying&hellip;</p>";
const char kStoppedHtml[] =
    "<!doctype html><p>triklet has stopped for a firmware update. Restart the receiver to use it again.</p>";

AsyncEventSource gEvents("/events");
WifiPageGuard gGuard = {0, 0};

struct ResponseCount
{
    RtosWord<uint32_t> open{0};
    RtosWord<uint32_t> unacked{0};
};
ResponseCount gFileCount;
ResponseCount gHeldCount;
void (*gObserver)() = nullptr;
void (*gStreamLost)() = nullptr;

void observe()
{
    if (gObserver != nullptr)
    {
        gObserver();
    }
}

RtosLock gPageLock;
using PageRequest = HeldRequest<AsyncWebServerRequest>;

void abortOnTimeout(void *, AsyncClient *c, uint32_t)
{
    c->abort();
}

const char kFrameHead[] = "event: status\ndata: ";
const char kFrameTail[] = "\n\n";

const size_t kWindowBytes = 1024;
char *gWindow = nullptr;

struct Stream
{
    AsyncEventSourceClient *source;
    AsyncClient *socket;
    StreamDrain drain;
    StreamFrame frame;
    uint32_t sentSeq;
    uint32_t opened;
    const char *notice;
    bool reset;
};

bool streamAdvance(Stream &s, Pass &pass);

void endLimits(Stream &s, uint32_t now)
{
    s.drain.supersede(now);
    s.socket->setAckTimeout(kSupersededAckMs);
}

void endStream(Stream &s, const char *notice, uint32_t now)
{
    s.notice = notice;
    s.frame.begin((uint16_t)strlen(notice), 0, 0, now);
    endLimits(s, now);
}

const size_t kStreamMax = 4;
Stream gStreams[kStreamMax] = {};
Stream *gNewest = nullptr;
uint32_t gOpened = 0;
RtosWord<uint32_t> gStreamCount(0);

RtosWord<bool> gClosed(false);

Stream *slotOf(void *arg, const AsyncClient *c)
{
    Stream *const s = static_cast<Stream *>(arg);
    return s->socket == c ? s : nullptr;
}

void streamTimeout(void *arg, AsyncClient *c, uint32_t)
{
    bool current = false;
    {
        RtosLock::Held held(gPageLock);
        if (Stream *const s = slotOf(arg, c))
        {
            s->reset = true;
            current = s == gNewest;
        }
    }
    c->abort();
    if (current && gStreamLost != nullptr)
    {
        gStreamLost();
    }
}

void streamPoll(void *arg, AsyncClient *c)
{
    bool timedOut;
    {
        RtosLock::Held held(gPageLock);
        Stream *const s = slotOf(arg, c);
        timedOut = s != nullptr && !s->reset && s->drain.poll(millis(), s->frame.unacked());
    }
    if (timedOut)
    {
        streamTimeout(arg, c, 0);
    }
}

void streamAck(void *arg, AsyncClient *c, size_t len, uint32_t)
{
    bool wrote = false;
    bool done = false;
    {
        RtosLock::Held held(gPageLock);
        Stream *const s = slotOf(arg, c);
        if (s != nullptr)
        {
            s->frame.acked(len);
        }
        if (s != nullptr && s->notice != nullptr && !s->reset)
        {
            Pass pass = {millis(), false};
            (void)streamAdvance(*s, pass);
            wrote = pass.wrote;
            done = gClosed.get() && !s->frame.writing() && s->frame.unacked() == 0;
        }
    }
    if (done)
    {
        c->close();
    }
    if (wrote)
    {
        observe();
    }
}

Stream *streamOf(const AsyncEventSourceClient *source)
{
    for (Stream &s : gStreams)
    {
        if (s.source == source)
        {
            return &s;
        }
    }
    return nullptr;
}

Stream *evictedSlot()
{
    uint32_t opened[kStreamMax];
    bool done[kStreamMax];
    for (size_t i = 0; i < kStreamMax; i++)
    {
        const Stream &s = gStreams[i];
        opened[i] = s.opened;
        done[i] = s.reset || (s.notice != nullptr && !s.frame.writing() && s.frame.unacked() == 0);
    }
    const size_t newest = gNewest != nullptr ? (size_t)(gNewest - gStreams) : kStreamMax;
    Stream &s = gStreams[streamToEvict(opened, done, kStreamMax, newest)];
    if (!s.reset)
    {
        s.socket->abort();
    }
    return &s;
}

void streamConnected(AsyncEventSourceClient *source)
{
    AsyncClient *const socket = source->client();
    const uint32_t now = millis();
    {
        RtosLock::Held held(gPageLock);
        Stream *s = streamOf(nullptr);
        if (s == nullptr)
        {
            s = evictedSlot();
        }
        else
        {
            gStreamCount.set(gStreamCount.get() + 1);
        }
        *s = Stream{source, socket, {}, {}, 0, ++gOpened, nullptr, false};
        s->drain.open(now);
        socket->setAckTimeout(kSseAckTimeoutMs);
        socket->onTimeout(streamTimeout, s);
        socket->onPoll(streamPoll, s);
        socket->onAck(streamAck, s);
        if (gClosed.get())
        {
            Pass pass = {now, false};
            endStream(*s, kClosedNotice, now);
            (void)streamAdvance(*s, pass);
        }
        else
        {
            if (gNewest != nullptr)
            {
                endLimits(*gNewest, now);
            }
            gNewest = s;
        }
    }
    observe();
}

void streamDisconnected(AsyncEventSourceClient *source)
{
    RtosLock::Held held(gPageLock);
    if (Stream *const s = streamOf(source))
    {
        if (s == gNewest)
        {
            gNewest = nullptr;
        }
        s->source = nullptr;
        gStreamCount.set(gStreamCount.get() - 1);
    }
}

PageRequest gPost;
bool gPostOpen = false;

void release()
{
    gPost.release();
    gPostOpen = false;
}

bool heapShort()
{
    if (gGuard.minFreeHeap != 0 && ESP.getFreeHeap() < gGuard.minFreeHeap)
    {
        return true;
    }
    return gGuard.minLargestBlock != 0 && ESP.getMaxAllocHeap() < gGuard.minLargestBlock;
}

const size_t kWaitingMax = 6;

struct Waiting
{
    PageRequest request;
    WifiPageAsset asset;
    bool pageOwn;
};

Waiting gWaiting[kWaitingMax];
size_t gWaitingHead = 0;
RtosWord<uint32_t> gWaitingCount(0);
size_t gInFlight = 0;

void endTurn()
{
    RtosLock::Held held(gPageLock);
    gInFlight--;
}

const size_t kUnackedMax = 2 * TCP_MSS;

static_assert(ASYNCWEBSERVER_VERSION_NUM == ASYNCWEBSERVER_VERSION_VAL(3, 8, 1),
              "the page's responses and the stream's client hooks use the server's internals: "
              "re-read them against the new version before moving the pin");

Go advanceFrame(AsyncClient *socket, StreamFrame &frame, const char *head, const char *body, const char *tail,
                Pass &pass)
{
    return writeFrame(*socket, frame, head, body, tail, pass, {gWindow, kWindowBytes, kUnackedMax}, wifiDocumentRead);
}

class PageResponse : public AsyncWebServerResponse
{
public:
    bool _sourceValid() const override { return true; }

    Go advance(AsyncClient *socket, Pass &pass)
    {
        const Go go = advanceFrame(socket, frame_, head_.c_str(), body_, "", pass);
        settle(frame_.unacked(), !frame_.writing());
        return go;
    }

protected:
    void define(int code, const char *type, size_t len, ResponseCount &count)
    {
        _code = code;
        _contentType = type;
        _contentLength = len;
        share_.open(count);
    }

    void closed() { share_.close(); }

    void assemble(AsyncWebServerRequest *r)
    {
        addHeader("Connection", "close", false);
        _assembleHead(head_, r->version());
        _headers.clear();
        _contentType = String();
        _state = RESPONSE_CONTENT;
    }

    void settle(size_t unacked, bool written)
    {
        const ResponseState was = _state == RESPONSE_CONTENT    ? ResponseState::Content
                                  : _state == RESPONSE_WAIT_ACK ? ResponseState::WaitAck
                                                                : ResponseState::Other;
        const ResponseState now = share_.settle(was, unacked, written);
        if (was == ResponseState::Content && now != was)
        {
            head_ = String();
        }
        if (now == ResponseState::WaitAck)
        {
            _state = RESPONSE_WAIT_ACK;
        }
        else if (now == ResponseState::End)
        {
            _state = RESPONSE_END;
        }
    }

    void step(AsyncWebServerRequest *r, size_t len)
    {
        frame_.acked(len);
        if (body_ != nullptr)
        {
            Pass pass = {millis(), false};
            (void)advance(r->client(), pass);
        }
        else
        {
            settle(frame_.unacked(), !frame_.writing());
        }
        if (turn_ && drain_.progress(millis(), len, frame_.unacked()))
        {
            r->client()->abort();
        }
    }

    void takeTurn(AsyncWebServerRequest *r, uint32_t now)
    {
        turn_ = true;
        drain_.watch(now, r->client()->getAckTimeout());
    }

    String head_;
    StreamFrame frame_;
    const char *body_ = nullptr;
    bool turn_ = false;
    StreamDrain drain_ = {};

private:
    ResponseShare<ResponseCount> share_;
};

class InPlaceResponse : public PageResponse
{
public:
    InPlaceResponse(int code, const char *type, const uint8_t *body, size_t len, bool turn = false)
    {
        define(code, type, len, gFileCount);
        body_ = (const char *)body;
        turn_ = turn;
    }

    ~InPlaceResponse() override
    {
        closed();
        if (turn_)
        {
            endTurn();
        }
    }

    void _respond(AsyncWebServerRequest *r) override
    {
        if (turn_)
        {
            takeTurn(r, millis());
        }
        assemble(r);
        frame_.begin((uint16_t)_headLength, (uint32_t)_contentLength, 0, millis());
        (void)_ack(r, 0, 0);
    }

    size_t _ack(AsyncWebServerRequest *r, size_t len, uint32_t) override
    {
        step(r, len);
        observe();
        return 0;
    }
};

DocumentHold gHold;

void fileHeaders(AsyncWebServerResponse *resp, bool pageOwn)
{
    resp->addHeader("Content-Encoding", "gzip");
    if (pageOwn)
    {
        resp->addHeader("Cache-Control", "no-cache");
    }
}

class HeldResponse : public PageResponse
{
public:
    ~HeldResponse() override
    {
        RtosLock::Held held(gPageLock);
        closed();
        if (turn_)
        {
            gInFlight--;
        }
    }

    void _respond(AsyncWebServerRequest *) override {}

    size_t _ack(AsyncWebServerRequest *r, size_t len, uint32_t) override
    {
        {
            RtosLock::Held held(gPageLock);
            step(r, len);
        }
        observe();
        return 0;
    }

    bool filled() const { return _state != RESPONSE_SETUP; }
    bool document() const { return filled() && body_ == nullptr; }
    bool writing() const { return frame_.writing(); }

    void fill(AsyncWebServerRequest *r, int code, const char *type, const char *body, size_t len, uint32_t now,
              uint32_t generation = 0)
    {
        define(code, type, len, gHeldCount);
        if (body == nullptr)
        {
            addHeader("Cache-Control", "no-cache", false);
        }
        assemble(r);
        body_ = body;
        frame_.begin((uint16_t)_headLength, (uint32_t)len, 0, now, generation);
    }

    void answer(AsyncWebServerRequest *r, const WifiAnswer &a, uint32_t now)
    {
        text_ = a.body;
        fill(r, a.code, "application/json", text_.c_str(), text_.length(), now);
    }

    void file(AsyncWebServerRequest *r, const WifiPageAsset &asset, bool pageOwn, uint32_t now)
    {
        fileHeaders(this, pageOwn);
        fill(r, 200, asset.type, (const char *)asset.gz, asset.len, now);
        takeTurn(r, now);
    }

private:
    String text_;
};

bool holdAnswer(PageRequest &slot, AsyncWebServerRequest *r)
{
    HeldResponse *const response = new (std::nothrow) HeldResponse();
    if (response == nullptr)
    {
        return false;
    }
    slot.hold(r, gPageLock, response);
    return true;
}

HeldResponse &heldResponse(AsyncWebServerRequest *r)
{
    return *static_cast<HeldResponse *>(r->getResponse());
}

bool startBody(AsyncWebServerRequest *r)
{
    Pass pass = {millis(), false};
    (void)heldResponse(r).advance(r->client(), pass);
    return pass.wrote;
}

void sendOrAbort(AsyncWebServerRequest *r, AsyncWebServerResponse *resp)
{
    if (resp == nullptr)
    {
        r->abort();
        return;
    }
    r->send(resp);
}

void sendHtml(AsyncWebServerRequest *r, const char *html)
{
    sendOrAbort(r, new (std::nothrow) InPlaceResponse(503, "text/html", (const uint8_t *)html, strlen(html)));
}

bool sendBody(AsyncWebServerRequest *r, const WifiPageAsset &asset, bool pageOwn)
{
    AsyncWebServerResponse *const resp = new (std::nothrow) InPlaceResponse(200, asset.type, asset.gz, asset.len, true);
    if (resp == nullptr)
    {
        return false;
    }
    fileHeaders(resp, pageOwn);
    r->send(resp);
    return true;
}

void sendAsset(AsyncWebServerRequest *r, const WifiPageAsset &asset, bool pageOwn)
{
    PageAdmit admit;
    {
        RtosLock::Held held(gPageLock);
        const size_t waiting = gWaitingCount.get();
        const bool ahead = !gClosed.get() && (gInFlight != 0 || waiting != 0);
        admit = pageAdmit(ahead, waiting, kWaitingMax, !ahead && pageOwn && heapShort(), pageOwn);
        Waiting &w = gWaiting[(gWaitingHead + waiting) % kWaitingMax];
        if (admit == PageAdmit::Wait && !holdAnswer(w.request, r))
        {
            admit = PageAdmit::Busy;
        }
        else if (admit == PageAdmit::Wait)
        {
            w.asset = {nullptr, asset.type, asset.gz, asset.len};
            w.pageOwn = pageOwn;
            gWaitingCount.set((uint32_t)(waiting + 1));
        }
        else if (admit == PageAdmit::Send)
        {
            gInFlight++;
        }
    }
    if (admit == PageAdmit::Send && !sendBody(r, asset, pageOwn))
    {
        endTurn();
        admit = PageAdmit::Busy;
    }
    if (admit == PageAdmit::Busy)
    {
        sendHtml(r, kBusyHtml);
    }
}

AsyncWebServerRequest *takeWaiting(const Waiting *&w)
{
    Waiting &head = gWaiting[gWaitingHead];
    AsyncWebServerRequest *const r = head.request.get();
    head.request.release();
    gWaitingHead = (gWaitingHead + 1) % kWaitingMax;
    gWaitingCount.set(gWaitingCount.get() - 1);
    w = &head;
    return r;
}

bool startWaiting(AsyncWebServerRequest *r, const Waiting &w, const char *refusal, uint32_t now)
{
    HeldResponse &response = heldResponse(r);
    if (refusal != nullptr)
    {
        response.fill(r, 503, "text/html", refusal, strlen(refusal), now);
    }
    else
    {
        gInFlight++;
        response.file(r, w.asset, w.pageOwn, now);
    }
    return startBody(r);
}

void startNext()
{
    bool wrote = false;
    while (gWaitingCount.get() != 0)
    {
        RtosLock::Held held(gPageLock);
        if (gInFlight != 0 || gWaitingCount.get() == 0)
        {
            break;
        }
        const Waiting *w;
        AsyncWebServerRequest *const r = takeWaiting(w);
        if (r == nullptr)
        {
            continue;
        }
        const bool busy = w->pageOwn && heapShort();
        wrote |= startWaiting(r, *w, busy ? kBusyHtml : nullptr, millis());
        if (!busy)
        {
            break;
        }
    }
    if (wrote)
    {
        observe();
    }
}

void handlePost(AsyncWebServerRequest *r, const WifiRoute &route)
{
    WifiRequest req(r);
    WifiAnswer a;
    if (route.post(req, a) == WifiPost::Held)
    {
        return;
    }
    if (req.held())
    {
        RtosLock::Held held(gPageLock);
        release();
    }
    wifiSend(r, a);
}

bool answerHeld(AsyncWebServerRequest *r, const WifiAnswer &a, uint32_t now)
{
    heldResponse(r).answer(r, a, now);
    return startBody(r);
}

void answerPending()
{
    WifiAnswer a;
    if (!wifiTakeAnswer(a))
    {
        return;
    }
    bool wrote = false;
    {
        RtosLock::Held held(gPageLock);
        if (AsyncWebServerRequest *const r = gPost.get())
        {
            wrote = answerHeld(r, a, millis());
        }
        release();
    }
    if (wrote)
    {
        observe();
    }
}

bool streamLive(const Stream &s)
{
    return s.source != nullptr && !s.reset;
}

bool streamAdvance(Stream &s, Pass &pass)
{
    switch (advanceFrame(s.socket, s.frame, s.notice != nullptr ? s.notice : kFrameHead, nullptr, kFrameTail, pass))
    {
    case Go::Going:
        pass.hold |= s.notice == nullptr;
        return true;
    case Go::Dead:
        s.reset = true;
        return false;
    case Go::Done:
        break;
    }
    return false;
}

void streamsWrite(const WifiDocument &doc, Pass &pass)
{
    bool owed = false;
    for (Stream &s : gStreams)
    {
        if (!streamLive(s) || &s == gNewest)
        {
            continue;
        }
        if (!s.frame.writing() && s.notice == nullptr)
        {
            endStream(s, kSuperseded, pass.now);
        }
        owed |= streamAdvance(s, pass);
    }
    if (gNewest == nullptr || !streamLive(*gNewest))
    {
        return;
    }
    Stream &s = *gNewest;
    const bool due = pass.joinable && doc.length != 0 && doc.seq != s.sentSeq;
    if (due && !owed && !s.frame.writing() && s.frame.unacked() == 0)
    {
        s.sentSeq = doc.seq;
        s.frame.begin(sizeof kFrameHead - 1, doc.length, sizeof kFrameTail - 1, pass.now, doc.generation);
    }
    (void)streamAdvance(s, pass);
}

const size_t kStatusMax = 2;
HeldRequests<AsyncWebServerRequest, kStatusMax> gStatus;

void handleStatus(AsyncWebServerRequest *r)
{
    bool held = false;
    {
        RtosLock::Held lock(gPageLock);
        if (PageRequest *const slot = gStatus.free())
        {
            held = holdAnswer(*slot, r);
        }
    }
    if (!held)
    {
        WifiAnswer busy;
        wifiErrorAnswer(busy, 503, RouteError::Busy);
        wifiSend(r, busy);
    }
}

void statusWrite(PageRequest &held, const WifiDocument &doc, Pass &pass)
{
    AsyncWebServerRequest *const r = held.get();
    if (r == nullptr)
    {
        return;
    }
    HeldResponse &response = heldResponse(r);
    if (!response.filled())
    {
        if (doc.length == 0)
        {
            WifiAnswer none;
            wifiErrorAnswer(none, 503, doc.why);
            response.answer(r, none, pass.now);
        }
        else if (!pass.joinable)
        {
            return;
        }
        else
        {
            response.fill(r, 200, "application/json", nullptr, doc.length, pass.now, doc.generation);
        }
    }
    if (response.advance(r->client(), pass) == Go::Going && response.document())
    {
        pass.hold = true;
        return;
    }
    held.release();
}

bool statusHeld()
{
    for (PageRequest &held : gStatus)
    {
        if (held.get() != nullptr)
        {
            return true;
        }
    }
    return false;
}

void closeHeld(const WifiAnswer &stopped, Pass &pass)
{
    AsyncWebServerRequest *const post = gPost.get();
    if (post != nullptr && !heldResponse(post).filled())
    {
        pass.wrote |= answerHeld(post, stopped, pass.now);
    }
    release();
    for (PageRequest &held : gStatus)
    {
        AsyncWebServerRequest *const r = held.get();
        if (r == nullptr)
        {
            continue;
        }
        HeldResponse &response = heldResponse(r);
        if (!response.filled())
        {
            pass.wrote |= answerHeld(r, stopped, pass.now);
        }
        else if (response.document() && response.writing())
        {
            r->client()->abort();
        }
        held.release();
    }
    while (gWaitingCount.get() != 0)
    {
        const Waiting *w;
        if (AsyncWebServerRequest *const r = takeWaiting(w))
        {
            pass.wrote |= startWaiting(r, *w, w->pageOwn ? kStoppedHtml : nullptr, pass.now);
        }
    }
}

void closeStreams(Pass &pass)
{
    gNewest = nullptr;
    for (Stream &s : gStreams)
    {
        if (!streamLive(s) || s.notice != nullptr)
        {
            continue;
        }
        if (s.frame.writing())
        {
            s.reset = true;
            s.socket->abort();
            continue;
        }
        endStream(s, kClosedNotice, pass.now);
        (void)streamAdvance(s, pass);
    }
}

void documentTick()
{
    const uint32_t now = millis();
    if (gStreamCount.get() == 0 && !statusHeld())
    {
        gHold.keep(false, now);
        wifiDocumentHold(false);
        return;
    }
    WifiDocument doc = wifiDocument();
    if (gWindow == nullptr)
    {
        doc.length = 0;
        doc.why = RouteError::NoMemory;
    }
    Pass pass = {now, gHold.joinable(now)};
    {
        RtosLock::Held held(gPageLock);
        streamsWrite(doc, pass);
        for (PageRequest &held : gStatus)
        {
            statusWrite(held, doc, pass);
        }
    }
    gHold.keep(pass.hold, now);
    wifiDocumentHold(pass.hold);
    if (pass.wrote)
    {
        observe();
    }
}

const WifiAnswer &stoppedAnswer()
{
    static const WifiAnswer a = [] {
        WifiAnswer built;
        wifiErrorAnswer(built, 503, RouteError::Stopped);
        return built;
    }();
    return a;
}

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
        if (!wifiPageTake(r))
        {
            return;
        }
        const Found f = find(r);
        if (gClosed.get() && f.kind != Kind::Favicon)
        {
            refuse(r, f.kind);
            return;
        }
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

    static void refuse(AsyncWebServerRequest *r, Kind kind)
    {
        if (kind == Kind::Asset)
        {
            sendHtml(r, kStoppedHtml);
            return;
        }
        wifiSend(r, stoppedAnswer());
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
    RtosLock::Held held(gPageLock);
    if (gPostOpen || !holdAnswer(gPost, request_))
    {
        return false;
    }
    gPostOpen = true;
    held_ = true;
    return true;
}

void wifiSend(AsyncWebServerRequest *r, const WifiAnswer &a)
{
    sendOrAbort(r, new (std::nothrow) AsyncBasicResponse(a.code, "application/json", a.body));
}

bool wifiPageTake(AsyncWebServerRequest *r)
{
    if (r->isSent())
    {
        return false;
    }
    r->client()->onTimeout(abortOnTimeout);
    return true;
}

void wifiPageRegister(AsyncWebServer &server, const WifiPageAsset *assets, size_t count, WifiPageGuard guard)
{
    gGuard = guard;

    gHandler.assets(assets, count);
    server.addHandler(&gHandler);

    gWindow = new (std::nothrow) char[kWindowBytes];
    gEvents.onConnect(streamConnected);
    gEvents.onDisconnect(streamDisconnected);
    server.addHandler(&gEvents);
}

void wifiPageSendAsset(AsyncWebServerRequest *r, const WifiPageAsset &asset)
{
    if (wifiPageTake(r))
    {
        sendAsset(r, asset, false);
    }
}

void wifiPageUpdate()
{
    answerPending();
    startNext();
    documentTick();
}

void wifiPageClose()
{
    Pass pass = {millis(), false};
    {
        RtosLock::Held held(gPageLock);
        if (gClosed.get())
        {
            return;
        }
        gClosed.set(true);
        closeHeld(stoppedAnswer(), pass);
        closeStreams(pass);
    }
    if (pass.wrote)
    {
        observe();
    }
}

bool wifiPageOpen()
{
    return !gClosed.get();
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
    return {gFileCount.open.get() + gHeldCount.open.get(), gFileCount.unacked.get() + gHeldCount.unacked.get(),
            gStreamCount.get(), gWaitingCount.get()};
}
