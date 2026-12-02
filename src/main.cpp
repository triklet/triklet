#include <Arduino.h>

#if CONFIG_FREERTOS_UNICORE
#include <esp_task_wdt.h>
#endif

#include "generated/target.h"
#include "BoardQuiesce.h"
#include "fcLinkService.h"
#include "bridgeState.h"
#include "cameraService.h"
#include "configService.h"
#include "devButton.h"
#include "devIndicator.h"
#include "firmwareUpdate.h"
#include "Identity.h"
#include "loopStats.h"
#include "setupService.h"
#include "loop.h"
// Binds Update's updater to Ota; only a bench image calls it here.
#include "Ota.h"
// Binds Config's blob store to Store.
#include "Store.h"
// Binds Msp's port to the FC UART.
#include "FcSerial.h"

// Every application start enters RUN, whatever the reset reason, and
// SETUP is reached from RUN alone. So setup() is straight-line.

void setup()
{
    // A de-energize, not a bring-up, so it precedes everything else.
    boardQuiesce();
    setupServiceBegin();
    firmwareUpdateBegin();

#if defined(CB_MAINT_BENCH)
    // Else the next power cycle reverts to the receiver firmware. No product
    // build takes this: its flash is single-occupant.
    (void)benchOtaClaimSlot();
#endif

    // The address a Factory Reset recorded, before the stack starts.
    identityBegin();
    // Before the configuration: its reconciliation asks NimBLE which bonds it holds.
    cameraServiceRadioBegin();
    configBegin();
    cameraServiceBegin();
    buttonBegin();
    indicatorBegin();
    fcLinkBegin();
    bridgeEnterRun(millis());
    // Last, so the boot's slow steps are not timed: a pass that holds the loop
    // task past the watchdog's timeout restarts the bridge, and GET_INFO
    // reports why it restarted.
    enableLoopWDT();
}

static void mainLoop()
{
    // One tick, so IDLE runs; the UART's 256-byte ring holds 22 ms.
    vTaskDelay(1);
    const uint32_t now = millis();
    loopNotePass(now);
    pump(now);
}

#if CONFIG_FREERTOS_UNICORE
// Arduino's loop task yields for five ticks every 2 s under unicore FreeRTOS
// (cores/esp32/main.cpp:27-33), so it is taken over as upstream does
// (elrs/src/src/rx_main.cpp:2152-2164); mainLoop's one-tick yield paces
// instead.
void loop() // Arduino.h declares it without [[noreturn]]; it never returns
{
    extern bool loopTaskWDTEnabled;
    for (;;)
    {
        if (loopTaskWDTEnabled)
        {
            esp_task_wdt_reset();
        }
        mainLoop();
    }
}
#else
void loop()
{
    mainLoop();
}
#endif
