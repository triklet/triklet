#include "FakeCameraRadio.h"

FakeCameraRadio radio;

bool FakeCameraRadio::hear(const BleBond &bond, uint32_t ms)
{
    if (count >= kAdverts)
    {
        return false;
    }
    BleAdvert &a = adverts[count++];
    a.bond = bond;
    a.ms = ms;
    return true;
}

void cameraRadioAddDrivers(CameraDrivers &drivers)
{
    if (radio.driver != nullptr)
    {
        drivers.add(*radio.driver);
    }
    radio.driversAdded = true;
}

void cameraRadioBegin(int runLevel, int setupLevel)
{
    radio.driversAddedAtBegin = radio.driversAdded;
    radio.begins++;
    radio.runLevel = runLevel;
    radio.setupLevel = setupLevel;
}

bool cameraRadioStarted()
{
    return radio.started;
}

bool cameraRadioTakeAdvert(BleAdvert &out)
{
    if (radio.next >= radio.count)
    {
        return false;
    }
    out = radio.adverts[radio.next++];
    return true;
}

void cameraRadioPublishScan(const BleScan &want)
{
    radio.published = want;
    radio.publishes++;
}

bool cameraRadioQuiet()
{
    return radio.quiet;
}
