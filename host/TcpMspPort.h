#pragma once

#include <stdint.h>

// The FC wire over a TCP socket, against a flight controller built as SITL.
// Non-blocking with TCP_NODELAY; TCP keeps no frame boundaries, so the decoder
// must cope with a frame arriving in pieces.

class TcpMspPort
{
public:
    TcpMspPort();
    ~TcpMspPort();

    // "127.0.0.1" and the port the launcher read from the simulator's banner.
    bool connect(const char *host, uint16_t port);
    void close();
    bool isOpen() const;

    bool write(const uint8_t *data, uint8_t len);
    uint8_t read(uint8_t *dst, uint8_t max);

    // The peer closed; reads return nothing from now on.
    bool peerClosed() const { return closed_; }

    // recv() or send() failed for a reason that is not "would block".
    bool failed() const { return failed_; }

    // A frame went out in part, leaving the FC's parser mid-frame; every later
    // write is refused and the run is void (a harness fault, not an FC one).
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
