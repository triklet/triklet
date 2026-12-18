#include "TcpMspPort.h"

#include <stdio.h>
#include <string.h>

#include "WinsockInit.h"

#if defined(_WIN32)

#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>

#define wsaAcquire cbWinsockAcquire
#define wsaRelease cbWinsockRelease

#define CB_INVALID_SOCK ((uintptr_t)INVALID_SOCKET)
#define CB_WOULDBLOCK (WSAGetLastError() == WSAEWOULDBLOCK)

TcpMspPort::TcpMspPort()
    : sock_(CB_INVALID_SOCK), closed_(false), failed_(false), poisoned_(false)
{
}

TcpMspPort::~TcpMspPort()
{
    close();
}

bool TcpMspPort::isOpen() const
{
    return sock_ != CB_INVALID_SOCK;
}

bool TcpMspPort::connect(const char *host, uint16_t port)
{
    close();
    if (!wsaAcquire())
    {
        return false;
    }

    char service[8];
    snprintf(service, sizeof(service), "%u", (unsigned)port);

    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    struct addrinfo *res = nullptr;
    if (getaddrinfo(host, service, &hints, &res) != 0 || res == nullptr)
    {
        wsaRelease();
        return false;
    }

    SOCKET s = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (s == INVALID_SOCKET)
    {
        freeaddrinfo(res);
        wsaRelease();
        return false;
    }

    if (::connect(s, res->ai_addr, (int)res->ai_addrlen) != 0)
    {
        closesocket(s);
        freeaddrinfo(res);
        wsaRelease();
        return false;
    }
    freeaddrinfo(res);

    u_long nb = 1;
    int one = 1;
    if (ioctlsocket(s, FIONBIO, &nb) != 0 || setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char *)&one, sizeof(one)) != 0)
    {
        closesocket(s);
        wsaRelease();
        return false;
    }

    sock_ = (uintptr_t)s;
    closed_ = false;
    failed_ = false;
    poisoned_ = false;
    return true;
}

void TcpMspPort::close()
{
    if (sock_ != CB_INVALID_SOCK)
    {
        closesocket((SOCKET)sock_);
        sock_ = CB_INVALID_SOCK;
        wsaRelease();
    }
}

bool TcpMspPort::write(const uint8_t *data, uint8_t len)
{
    if (!isOpen() || poisoned_ || len == 0)
    {
        return false;
    }
    const int n = send((SOCKET)sock_, (const char *)data, (int)len, 0);
    if (n == (int)len)
    {
        return true;
    }
    if (n < 0)
    {
        if (CB_WOULDBLOCK)
        {
            return false;
        }
        failed_ = true;
        return false;
    }
    poisoned_ = true;
    return false;
}

uint8_t TcpMspPort::read(uint8_t *dst, uint8_t max)
{
    if (!isOpen() || max == 0)
    {
        return 0;
    }
    const int n = recv((SOCKET)sock_, (char *)dst, (int)max, 0);
    if (n > 0)
    {
        return (uint8_t)n;
    }
    if (n == 0)
    {
        closed_ = true;
        return 0;
    }
    if (!CB_WOULDBLOCK)
    {
        failed_ = true;
    }
    return 0;
}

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
#define CB_WOULDBLOCK (errno == EWOULDBLOCK || errno == EAGAIN)

TcpMspPort::TcpMspPort()
    : sock_(CB_INVALID_SOCK), closed_(false), failed_(false), poisoned_(false)
{
}

TcpMspPort::~TcpMspPort()
{
    close();
}

bool TcpMspPort::isOpen() const
{
    return sock_ != CB_INVALID_SOCK;
}

bool TcpMspPort::connect(const char *host, uint16_t port)
{
    close();

    char service[8];
    snprintf(service, sizeof(service), "%u", (unsigned)port);

    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    struct addrinfo *res = nullptr;
    if (getaddrinfo(host, service, &hints, &res) != 0 || res == nullptr)
    {
        return false;
    }

    const int s = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (s < 0)
    {
        freeaddrinfo(res);
        return false;
    }

    if (::connect(s, res->ai_addr, res->ai_addrlen) != 0)
    {
        ::close(s);
        freeaddrinfo(res);
        return false;
    }
    freeaddrinfo(res);

    const int flags = fcntl(s, F_GETFL, 0);
    int one = 1;
    if (flags < 0 || fcntl(s, F_SETFL, flags | O_NONBLOCK) != 0 || setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one)) != 0)
    {
        ::close(s);
        return false;
    }

    sock_ = s;
    closed_ = false;
    failed_ = false;
    poisoned_ = false;
    return true;
}

void TcpMspPort::close()
{
    if (sock_ != CB_INVALID_SOCK)
    {
        ::close(sock_);
        sock_ = CB_INVALID_SOCK;
    }
}

bool TcpMspPort::write(const uint8_t *data, uint8_t len)
{
    if (!isOpen() || poisoned_ || len == 0)
    {
        return false;
    }
    const ssize_t n = send(sock_, data, len, MSG_NOSIGNAL);
    if (n == (ssize_t)len)
    {
        return true;
    }
    if (n < 0)
    {
        if (CB_WOULDBLOCK)
        {
            return false;
        }
        failed_ = true;
        return false;
    }
    poisoned_ = true;
    return false;
}

uint8_t TcpMspPort::read(uint8_t *dst, uint8_t max)
{
    if (!isOpen() || max == 0)
    {
        return 0;
    }
    const ssize_t n = recv(sock_, dst, max, 0);
    if (n > 0)
    {
        return (uint8_t)n;
    }
    if (n == 0)
    {
        closed_ = true;
        return 0;
    }
    if (!CB_WOULDBLOCK)
    {
        failed_ = true;
    }
    return 0;
}

#endif
