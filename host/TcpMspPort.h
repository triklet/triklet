#pragma once

#include <stdint.h>

class TcpMspPort
{
public:
    TcpMspPort();
    ~TcpMspPort();

    bool connect(const char *host, uint16_t port);
    void close();
    bool isOpen() const;

    bool write(const uint8_t *data, uint8_t len);
    uint8_t read(uint8_t *dst, uint8_t max);

    bool peerClosed() const { return closed_; }

    bool failed() const { return failed_; }

    bool poisoned() const { return poisoned_; }

private:
    TcpMspPort(const TcpMspPort &) = delete;
    TcpMspPort &operator=(const TcpMspPort &) = delete;

#if defined(_WIN32)
    uintptr_t sock_;
#else
    int sock_;
#endif
    bool closed_;
    bool failed_;
    bool poisoned_;
};
