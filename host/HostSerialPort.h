#pragma once

#include <stdint.h>

// The FC wire over a host serial device (a COM port or a tty), so the MSP
// client can run on a PC against a flight controller's USB port. Reads never
// block; writes may block briefly on a USB CDC endpoint.

class HostSerialPort
{
public:
    HostSerialPort();
    ~HostSerialPort();

    // "COM5" or "/dev/ttyACM0"; the rate matters only on a USB-UART adapter.
    bool open(const char *name, uint32_t baud);
    void close();
    bool isOpen() const;

    bool write(const uint8_t *data, uint8_t len);
    uint8_t read(uint8_t *dst, uint8_t max);

private:
    HostSerialPort(const HostSerialPort &) = delete;
    HostSerialPort &operator=(const HostSerialPort &) = delete;

#if defined(_WIN32)
    void *handle_;
#else
    int fd_;
#endif
};
