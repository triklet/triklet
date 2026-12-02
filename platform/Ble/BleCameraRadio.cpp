#if defined(CB_CAMERA)

#include "CameraRadio.h"

#include "BleCentral.h"
#include "GoProTransport.h"
#include "NanoTransport.h"
#include "RsdkTransport.h"

namespace
{

// A transport attaches itself to the central as it is constructed, so the
// central comes first, and each driver before its link.
BleCentral gCentral;
GoProDriver gGoPro;
NanoDriver gNano;
RsdkDriver gRsdk;
GoProTransport gGoProLink(gCentral, gGoPro);
NanoTransport gNanoLink(gCentral, gNano);
RsdkTransport gRsdkLink(gCentral, gRsdk);

} // namespace

// Registration order is match order. Every driver is in the image, so more
// than one camera family can be exercised; a release supports only the GoPro.
void cameraRadioAddDrivers(CameraDrivers &into)
{
    into.add(gGoPro);
    into.add(gNano);
    into.add(gRsdk);
}

void cameraRadioBegin(int runLevel, int setupLevel)
{
    gCentral.begin(runLevel, setupLevel);
    // With no worker nothing is posted and every connect fails.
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

#endif // CB_CAMERA
