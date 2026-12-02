#include "ConfigDefaults.h"

#include "TextCopy.h"

#include <string.h>

namespace
{

// The default network name, the Setup network's editable SSID before anyone
// edits it.
const char kDefaultSsid[] = "triklet";

// A fixed prefix and one digit, whose offset is the literal's length. n is
// 1..8, so one digit is the whole of it; `cap` must leave room for both.
template <uint8_t N>
void digitSuffixed(char *dst, const char (&prefix)[N], uint8_t cap, uint8_t n)
{
    copyBounded(dst, prefix, cap);
    dst[N - 1] = (char)('0' + (n % 10u));
    dst[N] = 0;
}

// The OSD name's default four characters: CAMn, with the same n as the name.
void defaultOsdName(char *dst, uint8_t n)
{
    static const char kPrefix[] = "CAM";
    digitSuffixed(dst, kPrefix, kCameraOsdNameChars, n);
}

// The OSD name's default: the lowest n whose CAMn no entry holds. At most seven
// other cameras hold a name, so one of the eight is always free.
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

// The default camera name: Camera n, for every model.
// A display name the owner renames, and the model is already shown
// beside it, so the default is not a model-family name.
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
    doc.bridge.lazyStart = false; // Off by default
    copyBounded(doc.bridge.setupSsid, kDefaultSsid, kSetupSsidChars);

    // Controls stay as ControlConfig constructs them: Trigger, aux 0,
    // Unassigned.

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
