#pragma once

#include <stdint.h>

enum class FcState : uint8_t
{
    Identifying,
    NotIdentified,
    UnsupportedVariant,
    UnsupportedVersion,
    Supported, // passed the floor; the capability probe comes next
};

inline const char *fcStateName(FcState s)
{
    switch (s)
    {
    case FcState::Identifying:
        return "Identifying";
    case FcState::NotIdentified:
        return "NotIdentified";
    case FcState::UnsupportedVariant:
        return "UnsupportedVariant";
    case FcState::UnsupportedVersion:
        return "UnsupportedVersion";
    case FcState::Supported:
        return "Supported";
    }
    return "?";
}

enum class FcVariant : uint8_t
{
    Unknown,
    Betaflight,
    Inav,
    Other, // Neither "BTFL" nor "INAV"
};

struct FcVersion
{
    uint8_t major;
    uint8_t minor;
    uint8_t patch;
};

// User-facing family names; the wire's four-character IDs stay in the adapters.
inline const char *fcVariantName(FcVariant v)
{
    switch (v)
    {
    case FcVariant::Unknown:
        return "Unknown";
    case FcVariant::Betaflight:
        return "Betaflight";
    case FcVariant::Inav:
        return "INAV";
    case FcVariant::Other:
        return "Other";
    }
    return "?";
}

// The FC lines a product supports: a floor per family and no ceiling, so a
// newer release of a supported family is supported. A family with no floor is
// unsupported. Each product passes its own to FcLink.
struct FcVersionFloors
{
    bool betaflight;
    FcVersion betaflightFloor;
    bool inav;
    FcVersion inavFloor;

    // False for a variant with no supported line.
    bool floor(FcVariant v, FcVersion &out) const
    {
        switch (v)
        {
        case FcVariant::Betaflight:
            out = betaflightFloor;
            return betaflight;
        case FcVariant::Inav:
            out = inavFloor;
            return inav;
        case FcVariant::Unknown:
        case FcVariant::Other:
            return false;
        }
        return false;
    }

    // Lexicographic over the byte triple, never the string.
    bool supports(FcVariant v, FcVersion ver) const
    {
        FcVersion f;
        if (!floor(v, f))
            return false;
        if (ver.major != f.major)
            return ver.major > f.major;
        if (ver.minor != f.minor)
            return ver.minor > f.minor;
        return ver.patch >= f.patch;
    }
};

// The standalone bridge's lines. 25, not 2025: Betaflight answers
// MSP_FC_VERSION with three bytes. INAV one patch below 8.0.1: every INAV
// source the MSP decoding follows is the same at 8.0.0.
constexpr FcVersionFloors kStandaloneFcFloors = {true, {25, 12, 5}, true, {8, 0, 0}};

// Built by FcLink::facts(), so product and harness report the same facts.
struct FcLinkFacts
{
    FcState state;
    FcVariant variant;
    FcVersion version;
    uint8_t apiMajor;
    uint8_t apiMinor;
    bool osdCapable;        // false until positively established
    bool rcCurrent;         // a valid sample inside FcLink's bound
    FcVersionFloors floors; // what the product supports, for the page

    FcLinkFacts()
        : state(FcState::Identifying), variant(FcVariant::Unknown), version(), apiMajor(0), apiMinor(0),
          osdCapable(false), rcCurrent(false), floors()
    {
    }
};
