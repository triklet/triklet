#include "FcSerial.h"

#include <hal/uart_ll.h>

#include "WireBurst.h"
#include "generated/target.h"

namespace
{

constexpr int kFcUart = 1;

uint32_t gOpenRate = 0;

bool gCounting = false;
WireBurst gBurst;

uint32_t rxWriteAddress(uart_dev_t *hw)
{
    return hw->mem_rx_status.val >> CB_UART_RX_WADDR_SHIFT;
}

// The auto-baud block only counts; it never moves the rate itself, and the
// receiver keeps decoding at the configured one while it runs. The address is
// taken after the restart, so bytes that arrive across it belong to no reading.
void restartWireCounters(uart_dev_t *hw)
{
    uart_ll_set_autobaud_en(hw, false);
    uart_ll_set_autobaud_en(hw, true);
    gBurst.restarted(rxWriteAddress(hw));
}

} // namespace

// Constructed on first use, so the FC link's statics can take it in any order.
HardwareSerial &fcSerial()
{
    static HardwareSerial uart(kFcUart);
    return uart;
}

void fcSerialOpen()
{
    fcSerial().begin(kFcBaud, SERIAL_8N1, CB_MSP_RX, CB_MSP_TX);
    gOpenRate = kFcBaud;
}

void fcSerialSetRate(uint32_t baud)
{
    if (baud == gOpenRate)
    {
        return;
    }
    fcSerial().updateBaudRate(baud);
    gOpenRate = baud;
}

void fcSerialStartWireCounters()
{
    restartWireCounters(UART_LL_GET_HW(kFcUart));
    gCounting = true;
}

// The pulse is in CB_UART_PULSE_CLOCK_HZ, the part's counter clock
// (scripts/target_model.py, UART_PULSE).
uint32_t fcSerialTakeWireBaud()
{
    if (!gCounting)
    {
        return 0;
    }
    uart_dev_t *hw = UART_LL_GET_HW(kFcUart);
    if (!gBurst.closed(rxWriteAddress(hw)))
    {
        return 0;
    }
    const uint32_t low = uart_ll_get_low_pulse_cnt(hw);
    restartWireCounters(hw);
    return low != 0 ? CB_UART_PULSE_CLOCK_HZ / low : 0;
}

// The TX FIFO is checked first, so a full one refuses the frame
// instead of blocking the loop until it drains.
bool mspPortWrite(const uint8_t *data, uint8_t len)
{
    HardwareSerial &uart = fcSerial();
    if (uart.availableForWrite() < (int)len)
    {
        return false;
    }
    return uart.write(data, len) == len;
}

// arduino-esp32 locks the UART driver per read(), so a byte at a time costs a
// locked entry each. Only what has arrived is asked for, so this cannot block.
uint8_t mspPortRead(uint8_t *dst, uint8_t max)
{
    HardwareSerial &uart = fcSerial();
    const int waiting = uart.available();
    if (waiting <= 0)
    {
        return 0;
    }
    const uint8_t want = (int)max < waiting ? max : (uint8_t)waiting;
    return (uint8_t)uart.readBytes(dst, want);
}
