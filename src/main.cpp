#include <Arduino.h>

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
#include "Ota.h"
#include "Store.h"
#include "FcSerial.h"

void setup()
{
    boardQuiesce();
    setupServiceBegin();
    firmwareUpdateBegin();

#if defined(CB_MAINT_BENCH)
    (void)benchOtaClaimSlot();
#endif

    identityBegin();
    cameraServiceRadioBegin();
    configBegin();
    cameraServiceBegin();
    buttonBegin();
    indicatorBegin();
    fcLinkBegin();
    bridgeEnterRun(millis());
    enableLoopWDT();
}

static void mainLoop()
{
    vTaskDelay(1);
    const uint32_t now = millis();
    loopNotePass(now);
    pump(now);
}

#if CONFIG_FREERTOS_UNICORE
void loop()
{
    for (;;)
    {
        loopFeedWatchdog();
        mainLoop();
    }
}
#else
void loop()
{
    mainLoop();
}
#endif
