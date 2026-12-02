#include "elrsSlave.h"

#if CB_ELRS_RESTORE

#include "slip.h"

// stub_flasher.cpp's two entry points, declared as upstream's integration does
// ([ELRS] src/lib/SerialUpdate/devSerialUpdate.cpp).
extern void start_esp_upload();
extern void stub_handle_rx_byte(char byte);

void elrsSlaveBegin(HardwareSerial &port)
{
    // Upstream compiles Serial in, being the FC UART on a receiver; the
    // bridge's is the one the target names (CB_MSP_RX/CB_MSP_TX), so it is
    // bound here.
    SLIP_set_port(&port);
    start_esp_upload();
}

void elrsSlaveFeed(uint8_t b)
{
    stub_handle_rx_byte((char)b);
}

#endif
