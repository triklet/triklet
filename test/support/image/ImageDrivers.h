#pragma once

// The image's registry: every driver, added in platform/Ble/BleCameraRadio.cpp's order.
#include "CameraDrivers.h"
#include "GoProDriver.h"
#include "NanoDriver.h"
#include "RsdkDriver.h"

struct ImageDrivers
{
    GoProDriver gopro;
    NanoDriver nano;
    RsdkDriver rsdk;
    CameraDrivers drivers;

    ImageDrivers()
    {
        drivers.add(gopro);
        drivers.add(nano);
        drivers.add(rsdk);
    }
    // The registry holds the members' addresses.
    ImageDrivers(const ImageDrivers &) = delete;
    ImageDrivers &operator=(const ImageDrivers &) = delete;
};
