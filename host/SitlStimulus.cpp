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

// MSP_SET_RAW_RC. Spelled here, once, with its number in the open, and
// NOWHERE ELSE in this tree -- above all not in lib/Msp/msp_ids.h, where its
// presence alone, not its use, would break the bridge's command allowlist. The
// harness asserts at the end of every run that this id never appeared
// outbound on the bridge's own socket.
const uint16_t kMspSetRawRc = 200;

// Betaflight SITL's RC port and packet. src/platform/SIMULATOR/sitl.c binds
// PORT_RC and switches rxRuntimeState.rxProvider to RX_PROVIDER_UDP on the
// first correct packet; the layout is its rc_packet, and SIMULATOR_MAX_RC_
// CHANNELS is 16, so the packet is always 16 channels wide however few the
// harness moves.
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

// ---- opening -----------------------------------------------------------------

namespace
{

// One place for the socket dance, so the two transports differ only in type.
#if defined(_WIN32)
uintptr_t openSocket(const char *host, uint16_t port, int type)
#else
int openSocket(const char *host, uint16_t port, int type)
#endif
{
    // BEFORE any socket call. On Windows this is not optional and not the
    // bridge port's job to have done first: host_fcsitl opens the stimulus
    // before it constructs the Rig, so nothing else has started Winsock yet.
    // Without this the run died with "cannot open the stimulus transport"
    // against a flight controller that was answering perfectly well. Released
    // in close(), and a no-op off Windows.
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

    // connect() on a UDP socket only fixes the peer; it sends nothing. That is
    // wanted here: it lets send() serve both transports unchanged.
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
        // Balances the acquire in openSocket(). Inside the isOpen() guard so a
        // close() on an already-closed stimulus does not decrement a count it
        // never incremented -- close() is called by open*() and the destructor
        // both, so it runs more often than a socket is actually opened.
        cbWinsockRelease();
        sock_ = CB_INVALID_SOCK;
    }
    mode_ = Mode::None;
}

// ---- sending -----------------------------------------------------------------

bool SitlStimulus::sendBetaflightUdp()
{
    BfRcPacket p;
    memset(&p, 0, sizeof(p));
    // Betaflight reads the stamp but does not gate on it; seconds since start
    // is what its own harness sends.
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
    // Channel values little-endian, two bytes each: MSP_SET_RAW_RC's payload.
    uint8_t payload[kChannels * 2];
    for (uint8_t i = 0; i < kChannels; i++)
    {
        payload[i * 2] = (uint8_t)(ch_[i] & 0xFF);
        payload[i * 2 + 1] = (uint8_t)(ch_[i] >> 8);
    }

    // The codec frames it, because the frame must be a real one: a stimulus
    // the FC silently rejects would look exactly like an FC that will not arm.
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
        return true; // not due yet; not a failure
    }
    nextDueMs_ = now + kInavRcIntervalMs;

    if (held_)
    {
        return true; // withheld on purpose; the transport is fine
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
