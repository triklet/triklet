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
    radio.begun = true;
    radio.begins++;
    radio.runLevel = runLevel;
    radio.setupLevel = setupLevel;
}

bool cameraRadioStarted()
{
    return radio.begun && radio.started;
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

void cameraRadioRefuseStoreWrites(bool refuse)
{
    radio.storeWritesRefused = refuse;
}

bool cameraRadioStop(uint32_t boundMs)
{
    radio.stops++;
    radio.stopBoundMs = boundMs;
    return radio.stopsInTime;
}
