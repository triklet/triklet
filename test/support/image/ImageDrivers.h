#pragma once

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
    ImageDrivers(const ImageDrivers &) = delete;
    ImageDrivers &operator=(const ImageDrivers &) = delete;
};
