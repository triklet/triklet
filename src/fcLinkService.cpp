#include <Arduino.h>

#include "generated/target.h"
#include "FcLink.h"
#include "FcSerial.h"
#include "FcStage.h"
#include "Maintenance.h"
#include "MspClient.h"
#include "Qualification.h"
#include "configService.h"
#include "fcLinkService.h"
#if CB_ELRS_RESTORE
#include "ElrsRestore.h"
#include "appElrsRestore.h"
#include "bridgeState.h"
#include "setupService.h"
#endif
#include "MspDeadline.h"

#if defined(CB_MAINT_BENCH)
#include <soc/soc_caps.h>
#if SOC_USB_SERIAL_JTAG_SUPPORTED
#include <HWCDC.h>
#endif
#endif

namespace
{

MspClient gMsp(kMspDeadlineMs);
BetaflightControlPoll gBfPoll(gMsp, kFcPollPeriodMs);
InavControlPoll gInavPoll(gMsp, kFcPollPeriodMs);
FcLink gLink(gMsp, kFcPollPeriodMs, kStandaloneFcFloors, gBfPoll, gInavPoll);

MaintenanceProtocol gMaint;

#if CB_ELRS_RESTORE
ElrsRestore gElrs(kFcBaud);

class ElrsTriggerSink : public MspOutOfFrameSink
{
public:
    void feed(uint8_t b) override
    {
        gElrs.feed(b);
        if (gElrs.takeTrigger())
        {
            elrsBeginSerialUpdate();
        }
    }
};
ElrsTriggerSink gTrigger;
MspOutOfFrameSinkPair gSinks(gMaint, gTrigger);
#endif

#if defined(CB_MAINT_BENCH) && SOC_USB_SERIAL_JTAG_SUPPORTED
HWCDC gUsb;

bool usbWrite(const uint8_t *data, uint8_t len)
{
    return gUsb.write(data, len) == len;
}

MaintenanceProtocol gMaintUsb(usbWrite);

void maintUsbDrain()
{
    while (gUsb.available() > 0)
    {
        gMaintUsb.feed((uint8_t)gUsb.read());
    }
}
#endif

bool gRunning = false;

} // namespace

void fcLinkBegin()
{
    fcSerialOpen();
#if defined(CB_MAINT_BENCH) && SOC_USB_SERIAL_JTAG_SUPPORTED
    gUsb.begin();
#endif
#if CB_ELRS_RESTORE
    gMsp.setOutOfFrameSink(&gSinks);
    fcSerialStartWireCounters();
#else
    gMsp.setOutOfFrameSink(&gMaint);
#endif
    fcStageBegin(gLink, configDocument().bridge.osdSend);
    gRunning = true;
}

void fcLinkUpdate(uint32_t now)
{
    if (!gRunning)
    {
        return;
    }
#if defined(CB_MAINT_BENCH) && SOC_USB_SERIAL_JTAG_SUPPORTED
    maintUsbDrain();
#endif
#if CB_ELRS_RESTORE
    if (setupSubstate() != SetupSubstate::FirmwareUpdate)
    {
        gElrs.pass(now, bridgeMode() == BridgeMode::Setup, gMsp.fcFrames(), fcSerialTakeWireBaud());
        const uint32_t rate = gElrs.listenRate();
        fcSerialSetRate(rate);
        gMsp.holdRequests(rate != kFcBaud);
    }
#else
    (void)now;
#endif
}

uint32_t fcLinkBaud()
{
    return kFcBaud;
}

void fcLinkRequestArmedReading(uint32_t deadline)
{
    gLink.requestArmedReading(deadline);
}

bool fcLinkTakeArmedReading(ArmedReading &out)
{
    return gLink.takeArmedReading(out);
}

#if defined(CB_MAINT_BENCH)
Print &fcLinkBenchOut()
{
    return fcSerial();
}
#endif
