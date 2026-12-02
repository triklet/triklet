#pragma once

#include <stdint.h>

#include "CameraLazy.h"
#include "CameraMode.h"

// The two OSD elements as uppercase text: the camera view, and the Setup-entry
// indications. Fields marked invalid are left blank.

static const uint8_t kOsdElementChars = 15; // Both platforms fit it
static const uint8_t kOsdNameChars = 4;     // OSD name; a space and ten for the state follow

struct OsdElements
{
    char status[kOsdElementChars + 1]; // element 1: name, space, state or warning
    char media[kOsdElementChars + 1];  // element 2: battery and capacity
};

// Most severe first. OsdView::offline outranks them all.
enum class OsdWarning : uint8_t
{
    RecStop, // a stop the bridge did not send, from a connected camera
    CamErr,
    CardFull,
    BatLow,
    CardLow,
};

inline uint8_t osdWarningBit(OsdWarning w)
{
    return (uint8_t)(1u << (uint8_t)w);
}

struct OsdView
{
    // One to four of [A-Z0-9], empty with no camera paired; uppercased here.
    char name[kOsdNameChars + 1];

    bool offline; // Element 1 reads OFFLINE, element 2 is blank
    // Standby reads STBY, Waking WAKE (element 2 blank); outranks offline.
    CameraLazy lazy;

    CameraMode mode;
    bool recording;
    // PHO SHOT / BST SHOT, latched by CameraTruth after a photo is
    // acknowledged.
    bool capturing;
    uint32_t recordingSeconds;

    uint8_t warnings; // osdWarningBit() flags; osdFormat() arbitrates

    bool batteryValid;
    uint8_t batteryPercent;
    CameraCapacity capacity;

    OsdView();
};

void osdFormat(const OsdView &v, OsdElements &out);

// Element 1 reads SETUP:ARM, SETUP:NOFC or SETUP:LATE, element 2 blank.
enum class OsdSetupRejection : uint8_t
{
    Armed,
    NoFc,
    Late,
};

void osdFormatSetupRejection(OsdSetupRejection r, OsdElements &out);

// SETUP 1/3 to SETUP 3/3 while the transmitter gesture is recognised.
void osdFormatGestureProgress(uint8_t pumps, OsdElements &out);
