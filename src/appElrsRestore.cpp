#include "generated/target.h"

#if CB_ELRS_RESTORE

#include <Arduino.h>

#include "FcSerial.h"
#include "appElrsRestore.h"
#include "elrsSlave.h"
#include "loopStats.h"

void elrsBeginSerialUpdate()
{
    HardwareSerial &port = fcSerial();

    port.println(CB_ELRS_TARGET_NAME);
    port.flush();

    elrsSlaveBegin(port);
    for (;;)
    {
        loopFeedWatchdog();
        uint8_t buf[64];
        const int n = port.read(buf, sizeof(buf));
        for (int i = 0; i < n; i++)
        {
            elrsSlaveFeed(buf[i]);
        }
        yield();
    }
}

#endif
