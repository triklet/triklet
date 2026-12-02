#pragma once

#include <stdint.h>

// The models with a row in CameraProfile.h. Values are stored in pairing
// records, so new models are appended, never renumbered.
enum class CameraModel : uint8_t
{
    Unknown = 0,
    GoPro = 1,
    OsmoNano = 2,
    Mission1Pro = 3,
    OsmoAction = 4,
    OsmoAction2 = 5,
    OsmoAction3 = 6,
    OsmoAction4 = 7,
    OsmoAction5Pro = 8,
    Osmo360 = 9,
    OsmoAction6 = 10,
    OsmoPocket3 = 11,
    OsmoPocket4 = 12,
    OsmoPocket4Pro = 13,
    Hero11Black = 14,
    Hero9Black = 15,
    Hero10Black = 16,
    Hero11BlackMini = 17,
    Hero13Black = 18,
};

const char *cameraModelName(CameraModel m);
