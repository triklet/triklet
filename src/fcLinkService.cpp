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

// The host command's Setup-entry authority: the maintenance protocol on the
// same wire, fed only the bytes no MSP frame claims. Reachable through the
// FC's passthrough and by nothing the bridge runs. Its BOOT_SETUP is a Setup
// request.
MaintenanceProtocol gMaint;

#if CB_ELRS_RESTORE
// The second protocol on this wire, not a verb in the maintenance one.
// Both parsers see every out-of-frame byte; they open on 0xA5 and 0xEC and
// neither can open on the other's traffic, so order does not matter.
ElrsRestore gElrs(kFcBaud);

// Announcing the name and serving the host follow a taken trigger at the byte
// that completes it, inside the drain, and elrsBeginSerialUpdate() does not
// return. Deciding after the drain instead would let the rest of this pass run
// first, and on a silent FC that is an identification request, which would
// land in front of the name the host reads next.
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
// A bench image on a chip with a USB serial port answers the same protocol
// there too, so a host drives it with no FC and no adapter: whole frames on
// their own wire, nothing to skip. A chip capability, as the core's own HWCDC
// is, not a board's. The FC's wire keeps its parser; the two share nothing.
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
    // The restore trigger's interlock (only while the FC link is Silent and the
    // bridge is not in SETUP) and its listening rates (more than one only while
    // Silent), settled before the drain: a port reopened mid-drain would lose
    // what had arrived at the old rate. Away from kFcBaud the FC cannot hear
    // MSP, so none is sent there. None of it runs while an update holds the
    // session.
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
