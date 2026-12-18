#pragma once

#include <stdint.h>

class HostSerialPort
{
public:
    HostSerialPort();
    ~HostSerialPort();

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
