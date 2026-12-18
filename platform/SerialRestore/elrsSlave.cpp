#include "elrsSlave.h"

#if CB_ELRS_RESTORE

#include "slip.h"

extern bool start_esp_upload();
extern void stub_handle_rx_byte(char byte);

void elrsSlaveBegin(HardwareSerial &port)
{
    SLIP_set_port(&port);
    if (!start_esp_upload())
    {
        ESP.restart();
    }
}

void elrsSlaveFeed(uint8_t b)
{
    stub_handle_rx_byte((char)b);
}

#endif
