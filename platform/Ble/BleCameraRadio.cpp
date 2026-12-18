#if defined(CB_CAMERA)

#include "CameraRadio.h"

#include "BleCentral.h"
#include "GoProTransport.h"
#include "NanoTransport.h"
#include "RsdkTransport.h"

namespace
{
BleCentral gCentral;
GoProDriver gGoPro;
NanoDriver gNano;
RsdkDriver gRsdk;
GoProTransport gGoProLink(gCentral, gGoPro);
NanoTransport gNanoLink(gCentral, gNano);
RsdkTransport gRsdkLink(gCentral, gRsdk);

} // namespace

void cameraRadioAddDrivers(CameraDrivers &into)
{
    into.add(gGoPro);
    into.add(gNano);
    into.add(gRsdk);
}

void cameraRadioBegin(int runLevel, int setupLevel)
{
    gCentral.begin(runLevel, setupLevel);
    if (gCentral.started())
    {
        gGoPro.attach(gCentral.commands(), gGoProLink.index());
        gNano.attach(gCentral.commands(), gNanoLink.index());
        gRsdk.attach(gCentral.commands(), gRsdkLink.index());
    }
}

bool cameraRadioStarted()
{
    return gCentral.started();
}

bool cameraRadioTakeAdvert(BleAdvert &out)
{
    return gCentral.takeAdvert(out);
}

void cameraRadioPublishScan(const BleScan &want)
{
    gCentral.abandonOvertakenDial();
    gCentral.publishScan(want);
}

bool cameraRadioQuiet()
{
    return gCentral.radioQuiet();
}

void cameraRadioRefuseStoreWrites(bool refuse)
{
    BleCentral::refuseStoreWrites(refuse);
}

bool cameraRadioStop(uint32_t boundMs)
{
    return gCentral.stop(boundMs);
}

#endif
