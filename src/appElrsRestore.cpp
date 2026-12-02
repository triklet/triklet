#include "generated/target.h"

// Absent, not inert, on a target not built on ExpressLRS receiver hardware,
// which has no upstream hardware name to announce.
#if CB_ELRS_RESTORE

#include <Arduino.h>

#include "FcSerial.h"
#include "appElrsRestore.h"
#include "elrsSlave.h"

void elrsBeginSerialUpdate()
{
    HardwareSerial &port = fcSerial();

    // Announce the upstream hardware-target name, upstream's first act
    // (reset_into_bootloader in [ELRS] src/src/rx_main.cpp). The host reads
    // exactly one line with a timeout and compares it to the firmware it
    // selected ([ELRS] BFinitPassthrough.py). It goes out whatever happens
    // next, so a wrong-image check runs even when the session then fails. The
    // name is the HARDWARE's, never this firmware's.
    port.println(CB_ELRS_TARGET_NAME);
    port.flush();

    // Serve the host. From here the UART belongs to the host's esptool, so
    // this call never returns: the session ends in ESP.restart() out of the
    // slave's flash_end or in a power cycle. Taking the port from MspClient
    // loses nothing: the host closes its port after reading the name and waits
    // half a second before esptool's first sync, so nothing is in flight.
    //
    // "Only an application slot" is upstream's property: handle_flash_begin
    // ignores esptool's offset (0x10000) and writes through Arduino Update to
    // the INACTIVE OTA slot. Neither the bootloader nor the partition table is
    // addressable, so the partition geometry cannot be moved by it, and because
    // targets/*_partitions.csv carries ExpressLRS 4.1.0's own boundaries, what
    // lands in that slot boots.
    //
    // The rate is whatever the trigger arrived at, deliberately untouched: the
    // host set the FC's passthrough baud once (420000 for the betaflight upload
    // method) and uses it for the CLI, the trigger, this line and every esptool
    // frame. esptool is passed --baud equal to its initial baud, so it never
    // sends ESP_SET_BAUD.
    elrsSlaveBegin(port);
    for (;;)
    {
        uint8_t buf[64];
        const int n = port.read(buf, sizeof(buf));
        for (int i = 0; i < n; i++)
        {
            elrsSlaveFeed(buf[i]);
        }
        // Upstream's loop has no yield; this keeps the idle task fed.
        yield();
    }
}

#endif
