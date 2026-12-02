#pragma once

#include <stdint.h>

#include "CameraDriver.h"

// Capability is keyed by model, never by a live connection: the UI lists every
// paired camera with nothing connected. supportedModes is what the model
// offers, drivableModes what this release can command (MISSION 1 Pro offers
// Burst and is not driven to it). Other is never in either mask. `confirmed`
// false with an empty mask means "not established", never "absent".
struct CameraProfile
{
    uint16_t supportedModes;
    uint16_t drivableModes; // always a subset of supportedModes
    bool confirmed;

    CameraProfile()
        : supportedModes(0), drivableModes(0), confirmed(false) {}
    CameraProfile(uint16_t supported, uint16_t drivable, bool known)
        : supportedModes(supported), drivableModes(drivable), confirmed(known) {}
};

enum class CameraSupport : uint8_t
{
    Unsupported, // known incompatible, or protocol support not demonstrated
    Expected,    // protocol-compatible; the finished driver is not qualified
    Verified,    // the full qualification suite passed at a stated firmware
};

inline const char *cameraSupportName(CameraSupport s)
{
    switch (s)
    {
    case CameraSupport::Unsupported:
        return "Unsupported";
    case CameraSupport::Expected:
        return "Expected";
    case CameraSupport::Verified:
        return "Verified";
    }
    return "?";
}

// Only Unsupported is marked on the page; Expected raises no condition and
// gates nothing.
CameraSupport cameraSupportFor(CameraModel model);

// Every model answers; Unknown gets an unconfirmed profile.
const CameraProfile &cameraProfileFor(CameraModel model);

// Modes the model does not drive: dead Selector regions and notes on the Setup
// card. An unconfirmed profile lacks nothing.
uint16_t cameraModesLacked(const CameraProfile &profile);
uint16_t cameraModesLacked(CameraModel model);

// Where the bind material lives. Bridge: a BLE bond the key store holds, so a
// record naming a missing bond is unusable. Camera: a registration the camera
// keeps (the Nano's DUML pairing), learned lost only by connecting. Unknown
// answers Bridge.
enum class BindKeyHome : uint8_t
{
    Bridge,
    Camera,
};

BindKeyHome bindKeyHomeFor(CameraModel model);

// What every model of one protocol shares, so a new model of a known protocol
// is one row.
struct CameraProtocolFacts
{
    BindKeyHome bindKeyHome;
    bool readinessNeedsActiveScan;
    bool advertisesReadiness; // the advertisement says awake or asleep at all
    bool wakesByBroadcast;    // silent while asleep: woken by a broadcast before the connect
};

const CameraProtocolFacts &cameraProtocolFacts(CameraProtocol protocol);

// A model named only by its advertisement speaks no protocol here and is never
// paired.
struct CameraModelFacts
{
    CameraModel model;
    CameraMaker maker;
    CameraProtocol protocol;
    CameraSupport support;
    uint32_t advertisedId; // the id its maker's advertisement carries; 0 where it carries none
    uint32_t reportedId;   // the id the camera gives itself at the bind; 0 where it gives none
    const char *name;
    const CameraProfile &profile;
};

// One row per model, Unknown's first; a model past the last is Unknown's row.
constexpr uint8_t kCameraModelRows = static_cast<uint8_t>(CameraModel::Hero13Black) + 1;

const CameraModelFacts &cameraModelFacts(CameraModel model);

// Unknown where no row matches; reported ids are per protocol, advertised ids
// per maker.
CameraModel cameraModelReported(CameraProtocol protocol, uint32_t id);
CameraModel cameraModelAdvertised(CameraMaker maker, uint32_t id);

// Its row's name, or with none its maker's.
const char *cameraShownName(const AdvertIdentity &id);

// The Nano sends its manufacturer data only in its scan response, so a passive
// scan reads its readiness as Unknown, which ranks as awake: a sleeping Nano
// can be selected ahead of an awake camera below it. A protocol fact: the
// radio's scan policy alone owns the scan type.
bool readinessNeedsActiveScan(CameraModel model);

bool advertisesReadiness(CameraModel model);

// Unheard, such a camera may be asleep rather than gone.
bool wakesByBroadcast(CameraModel model);
