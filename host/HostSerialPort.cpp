#include "HostSerialPort.h"

#include <string.h>

#if defined(_WIN32)

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <string>

HostSerialPort::HostSerialPort()
    : handle_(INVALID_HANDLE_VALUE) {}
HostSerialPort::~HostSerialPort()
{
    close();
}

bool HostSerialPort::isOpen() const
{
    return handle_ != INVALID_HANDLE_VALUE;
}

bool HostSerialPort::open(const char *name, uint32_t baud)
{
    close();

    // COM10 and above need the device namespace; the prefix is harmless below.
    std::string path = name;
    if (path.rfind("\\\\.\\", 0) != 0)
    {
        path = "\\\\.\\" + path;
    }

    HANDLE h = CreateFileA(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                           OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE)
    {
        return false;
    }

    DCB dcb;
    memset(&dcb, 0, sizeof(dcb));
    dcb.DCBlength = sizeof(dcb);
    if (!GetCommState(h, &dcb))
    {
        CloseHandle(h);
        return false;
    }
    dcb.BaudRate = baud;
    dcb.ByteSize = 8;
    dcb.Parity = NOPARITY;
    dcb.StopBits = ONESTOPBIT;
    dcb.fBinary = TRUE;
    dcb.fParity = FALSE;
    dcb.fOutxCtsFlow = FALSE;
    dcb.fOutxDsrFlow = FALSE;
    dcb.fDsrSensitivity = FALSE;
    dcb.fOutX = FALSE;
    dcb.fInX = FALSE;
    dcb.fNull = FALSE;
    // Asserted, as the configurator asserts it: a CDC device may gate its
    // output on the host declaring itself present.
    dcb.fDtrControl = DTR_CONTROL_ENABLE;
    dcb.fRtsControl = RTS_CONTROL_ENABLE;
    if (!SetCommState(h, &dcb))
    {
        CloseHandle(h);
        return false;
    }

    // Return immediately with what is buffered: this is what makes read()
    // non-blocking, and it is a property of the handle, not of each call.
    COMMTIMEOUTS t;
    memset(&t, 0, sizeof(t));
    t.ReadIntervalTimeout = MAXDWORD;
    t.ReadTotalTimeoutMultiplier = 0;
    t.ReadTotalTimeoutConstant = 0;
    t.WriteTotalTimeoutConstant = 100;
    if (!SetCommTimeouts(h, &t))
    {
        CloseHandle(h);
        return false;
    }

    PurgeComm(h, PURGE_RXCLEAR | PURGE_TXCLEAR);
    handle_ = h;
    return true;
}

void HostSerialPort::close()
{
    if (handle_ != INVALID_HANDLE_VALUE)
    {
        CloseHandle(handle_);
        handle_ = INVALID_HANDLE_VALUE;
    }
}

bool HostSerialPort::write(const uint8_t *data, uint8_t len)
{
    if (!isOpen())
    {
        return false;
    }
    DWORD n = 0;
    return WriteFile(handle_, data, len, &n, nullptr) && n == len;
}

uint8_t HostSerialPort::read(uint8_t *dst, uint8_t max)
{
    if (!isOpen() || max == 0)
    {
        return 0;
    }
    DWORD n = 0;
    if (!ReadFile(handle_, dst, max, &n, nullptr))
    {
        return 0;
    }
    return (uint8_t)n;
}

#else

#include <errno.h>
#include <fcntl.h>
#include <termios.h>
#include <unistd.h>

HostSerialPort::HostSerialPort()
    : fd_(-1) {}
HostSerialPort::~HostSerialPort()
{
    close();
}

bool HostSerialPort::isOpen() const
{
    return fd_ >= 0;
}

static speed_t speedFor(uint32_t baud)
{
    switch (baud)
    {
    case 9600:
        return B9600;
    case 19200:
        return B19200;
    case 38400:
        return B38400;
    case 57600:
        return B57600;
    case 115200:
        return B115200;
    case 230400:
        return B230400;
    default:
        return B115200;
    }
}

bool HostSerialPort::open(const char *name, uint32_t baud)
{
    close();

    const int fd = ::open(name, O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (fd < 0)
    {
        return false;
    }

    struct termios tio;
    if (tcgetattr(fd, &tio) != 0)
    {
        ::close(fd);
        return false;
    }
    cfmakeraw(&tio);
    cfsetispeed(&tio, speedFor(baud));
    cfsetospeed(&tio, speedFor(baud));
    tio.c_cflag |= CLOCAL | CREAD;
    tio.c_cflag &= ~CRTSCTS;
    // O_NONBLOCK already makes an empty read return at once; these keep it so
    // if a caller ever clears the flag.
    tio.c_cc[VMIN] = 0;
    tio.c_cc[VTIME] = 0;
    if (tcsetattr(fd, TCSANOW, &tio) != 0)
    {
        ::close(fd);
        return false;
    }

    tcflush(fd, TCIOFLUSH);
    fd_ = fd;
    return true;
}

void HostSerialPort::close()
{
    if (fd_ >= 0)
    {
        ::close(fd_);
        fd_ = -1;
    }
}

bool HostSerialPort::write(const uint8_t *data, uint8_t len)
{
    if (!isOpen())
    {
        return false;
    }
    // A CDC endpoint takes a frame this small whole; a short write here would
    // mean the device is wedged, and the frame is then refused rather than
    // completed later, which is what the target's port does too.
    const ssize_t n = ::write(fd_, data, len);
    return n == (ssize_t)len;
}

uint8_t HostSerialPort::read(uint8_t *dst, uint8_t max)
{
    if (!isOpen() || max == 0)
    {
        return 0;
    }
    const ssize_t n = ::read(fd_, dst, max);
    return n > 0 ? (uint8_t)n : 0;
}

#endif
