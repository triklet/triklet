#include "SitlStimulus.h"

#include <stdio.h>
#include <string.h>

#include "MspCodec.h"
#include "WinsockInit.h"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#define CB_INVALID_SOCK ((uintptr_t)INVALID_SOCKET)
#else
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>
#define CB_INVALID_SOCK (-1)
#endif

namespace
{
const uint16_t kMspSetRawRc = 200;

const uint8_t kBfUdpChannels = 16;

struct BfRcPacket
{
    double timestamp;
    uint16_t channels[kBfUdpChannels];
};

} // namespace

SitlStimulus::SitlStimulus()
    : mode_(Mode::None), held_(false), ch_(), nextDueMs_(0), sent_(0), firstSentMs_(0), sock_(CB_INVALID_SOCK)
{
    neutral();
}

SitlStimulus::~SitlStimulus()
{
    close();
}

bool SitlStimulus::isOpen() const
{
    return sock_ != CB_INVALID_SOCK;
}

void SitlStimulus::neutral()
{
    for (uint8_t i = 0; i < kChannels; i++)
    {
        ch_[i] = kCentre;
    }
    ch_[kThrottle] = kThrottleLow;
    ch_[kAux1] = kSwitchLow;
}

void SitlStimulus::set(Channel c, uint16_t us)
{
    if ((uint8_t)c < kChannels)
    {
        ch_[(uint8_t)c] = us;
    }
}

namespace
{
#if defined(_WIN32)
uintptr_t openSocket(const char *host, uint16_t port, int type)
#else
int openSocket(const char *host, uint16_t port, int type)
#endif
{
    if (!cbWinsockAcquire())
    {
        return CB_INVALID_SOCK;
    }

    char service[8];
    snprintf(service, sizeof(service), "%u", (unsigned)port);

    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = type;

    struct addrinfo *res = nullptr;
    if (getaddrinfo(host, service, &hints, &res) != 0 || res == nullptr)
    {
        cbWinsockRelease();
        return CB_INVALID_SOCK;
    }

#if defined(_WIN32)
    const SOCKET s = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    const bool bad = (s == INVALID_SOCKET);
#else
    const int s = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    const bool bad = (s < 0);
#endif
    if (bad)
    {
        freeaddrinfo(res);
        cbWinsockRelease();
        return CB_INVALID_SOCK;
    }

    if (::connect(s, res->ai_addr, (int)res->ai_addrlen) != 0)
    {
        freeaddrinfo(res);
#if defined(_WIN32)
        closesocket(s);
#else
        ::close(s);
#endif
        cbWinsockRelease();
        return CB_INVALID_SOCK;
    }
    freeaddrinfo(res);

#if defined(_WIN32)
    u_long nb = 1;
    ioctlsocket(s, FIONBIO, &nb);
    return (uintptr_t)s;
#else
    const int flags = fcntl(s, F_GETFL, 0);
    if (flags >= 0)
    {
        fcntl(s, F_SETFL, flags | O_NONBLOCK);
    }
    return s;
#endif
}

} // namespace

bool SitlStimulus::openBetaflightUdp(const char *host, uint16_t rcPort)
{
    close();
    sock_ = openSocket(host, rcPort, SOCK_DGRAM);
    if (!isOpen())
    {
        return false;
    }
    mode_ = Mode::BetaflightUdp;
    nextDueMs_ = 0;
    return true;
}

bool SitlStimulus::openInavMsp(const char *host, uint16_t mspPort)
{
    close();
    sock_ = openSocket(host, mspPort, SOCK_STREAM);
    if (!isOpen())
    {
        return false;
    }
    mode_ = Mode::InavMsp;
    nextDueMs_ = 0;
    return true;
}

void SitlStimulus::close()
{
    if (isOpen())
    {
#if defined(_WIN32)
        closesocket((SOCKET)sock_);
#else
        ::close(sock_);
#endif
        cbWinsockRelease();
        sock_ = CB_INVALID_SOCK;
    }
    mode_ = Mode::None;
}

bool SitlStimulus::sendBetaflightUdp()
{
    BfRcPacket p;
    memset(&p, 0, sizeof(p));
    p.timestamp = (double)sent_ * ((double)kInavRcIntervalMs / 1000.0);
    for (uint8_t i = 0; i < kBfUdpChannels; i++)
    {
        p.channels[i] = i < kChannels ? ch_[i] : kCentre;
    }
    p.channels[kThrottle] = ch_[kThrottle];

#if defined(_WIN32)
    const int n = send((SOCKET)sock_, (const char *)&p, (int)sizeof(p), 0);
#else
    const ssize_t n = send(sock_, &p, sizeof(p), MSG_NOSIGNAL);
#endif
    return n == (int)sizeof(p);
}

bool SitlStimulus::sendInavMsp()
{
    uint8_t payload[kChannels * 2];
    for (uint8_t i = 0; i < kChannels; i++)
    {
        payload[i * 2] = (uint8_t)(ch_[i] & 0xFF);
        payload[i * 2 + 1] = (uint8_t)(ch_[i] >> 8);
    }

    uint8_t frame[kMspRequestLen + sizeof(payload)];
    const uint8_t len =
        mspEncodeFrame(kMspSetRawRc, payload, (uint8_t)sizeof(payload), frame, (uint8_t)sizeof(frame));
    if (len == 0)
    {
        return false;
    }

#if defined(_WIN32)
    const int n = send((SOCKET)sock_, (const char *)frame, (int)len, 0);
#else
    const ssize_t n = send(sock_, frame, len, MSG_NOSIGNAL);
#endif
    return n == (int)len;
}

bool SitlStimulus::pump(uint32_t now)
{
    if (!isOpen())
    {
        return false;
    }
    if (nextDueMs_ != 0 && (int32_t)(now - nextDueMs_) < 0)
    {
        return true;
    }
    nextDueMs_ = now + kInavRcIntervalMs;

    if (held_)
    {
        return true;
    }

    const bool ok = mode_ == Mode::BetaflightUdp ? sendBetaflightUdp() : sendInavMsp();
    if (ok)
    {
        if (sent_ == 0)
        {
            firstSentMs_ = now;
        }
        sent_++;
    }
    return ok;
}
