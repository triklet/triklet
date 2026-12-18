#pragma once

#include "CameraRadio.h"

struct FakeCameraRadio
{
    static const uint8_t kAdverts = 4;

    CameraDriver *driver = nullptr;
    bool begun = false;
    bool started = true;
    bool quiet = true;

    bool driversAdded = false;
    bool driversAddedAtBegin = false;
    uint8_t begins = 0;
    int runLevel = 0;
    int setupLevel = 0;
    uint16_t publishes = 0;
    BleScan published;

    bool storeWritesRefused = false;

    bool stopsInTime = true;
    uint8_t stops = 0;
    uint32_t stopBoundMs = 0;

    bool hear(const BleBond &bond, uint32_t ms);
    uint8_t waiting() const { return (uint8_t)(count - next); }

    BleAdvert adverts[kAdverts] = {};
    uint8_t count = 0;
    uint8_t next = 0;
};

extern FakeCameraRadio radio;
