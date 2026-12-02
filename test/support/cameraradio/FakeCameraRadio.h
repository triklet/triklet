#pragma once

#include "CameraRadio.h"

// The camera radio as a native suite binds it: the stack's radio functions
// answer from `radio`, one per binary, which a suite resets in setUp(). It adds
// `driver` alone, so with none set the image it stands for serves no camera.
struct FakeCameraRadio
{
    static const uint8_t kAdverts = 4;

    CameraDriver *driver = nullptr; // set before cameraStackRadioBegin()
    bool started = true;
    bool quiet = true; // the worker's word that the radio is idle

    bool driversAdded = false;
    bool driversAddedAtBegin = false;
    uint8_t begins = 0;
    int runLevel = 0;
    int setupLevel = 0;
    uint16_t publishes = 0;
    BleScan published; // the last want

    // An advertisement for the next pass to take; false when the queue is full.
    bool hear(const BleBond &bond, uint32_t ms);
    uint8_t waiting() const { return (uint8_t)(count - next); }

    BleAdvert adverts[kAdverts] = {};
    uint8_t count = 0;
    uint8_t next = 0;
};

extern FakeCameraRadio radio;
