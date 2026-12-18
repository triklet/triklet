#include "ConfigDefaults.h"

#include "TextCopy.h"

#include <string.h>

namespace
{
const char kDefaultSsid[] = "triklet";

template <uint8_t N>
void digitSuffixed(char *dst, const char (&prefix)[N], uint8_t cap, uint8_t n)
{
    copyBounded(dst, prefix, cap);
    dst[N - 1] = (char)('0' + (n % 10u));
    dst[N] = 0;
}

void defaultOsdName(char *dst, uint8_t n)
{
    static const char kPrefix[] = "CAM";
    digitSuffixed(dst, kPrefix, kCameraOsdNameChars, n);
}

uint8_t lowestFreeDefault(const ConfigDocument &others)
{
    for (uint8_t n = 1; n <= kCameraSlots; n++)
    {
        char want[kCameraOsdNameChars + 1];
        defaultOsdName(want, n);
        bool held = false;
        for (const CameraConfig &c : others.cameras)
        {
            held = held || (c.used() && strcmp(c.osdName, want) == 0);
        }
        if (!held)
        {
            return n;
        }
    }
    return kCameraSlots;
}

void defaultCameraName(char *dst, uint8_t n)
{
    static const char kPrefix[] = "Camera ";
    digitSuffixed(dst, kPrefix, kCameraNameChars, n);
}

} // namespace

CameraConfig ConfigDefaults::makeCamera(uint8_t slot, const ConfigDocument &others)
{
    const uint8_t n = lowestFreeDefault(others);
    CameraConfig c;
    c.slot = slot;
    defaultCameraName(c.cameraName, n);
    defaultOsdName(c.osdName, n);
    return c;
}

ConfigDocument ConfigDefaults::make(const PairSet &paired)
{
    ConfigDocument doc;

    doc.bridge.enabledModes = cameraModeBit(CameraMode::Video);
    doc.bridge.osdSend = true;
    doc.bridge.cameraFunction = true;
    doc.bridge.lazyStart = false;
    copyBounded(doc.bridge.setupSsid, kDefaultSsid, kSetupSsidChars);

    uint8_t rank = 0;
    for (uint8_t i = 0; i < kCameraSlots; i++)
    {
        const PairRecord &r = paired.records[i];
        if (!r.used())
        {
            continue;
        }
        CameraConfig &c = doc.cameras[i];
        c = makeCamera(r.slot, doc);
        c.priorityRank = ++rank;
    }
    return doc;
}
