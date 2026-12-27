#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

enum class FcState : uint8_t
{
    Identifying,
    NotIdentified,
    UnsupportedVariant,
    UnsupportedVersion,
    Supported,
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

inline bool fcAnswered(FcState s)
{
    switch (s)
    {
    case FcState::UnsupportedVariant:
    case FcState::UnsupportedVersion:
    case FcState::Supported:
        return true;
    case FcState::Identifying:
    case FcState::NotIdentified:
        break;
    }
    return false;
}

enum class FcVariant : uint8_t
{
    Unknown,
    Betaflight,
    Inav,
    Other,
};

struct FcVersion
{
    uint8_t major;
    uint8_t minor;
    uint8_t patch;
};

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

inline void fcVersionText(FcVariant v, FcVersion ver, char *out, size_t cap)
{
    const unsigned major = v == FcVariant::Betaflight && ver.major >= 25 ? 2000u + ver.major : ver.major;
    snprintf(out, cap, "%u.%u.%u", major, (unsigned)ver.minor, (unsigned)ver.patch);
}

struct FcVersionFloors
{
    bool betaflight;
    FcVersion betaflightFloor;
    bool inav;
    FcVersion inavFloor;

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

constexpr FcVersionFloors kStandaloneFcFloors = {true, {25, 12, 5}, true, {8, 0, 0}};

struct FcLinkFacts
{
    FcState state;
    FcVariant variant;
    FcVersion version;
    uint8_t apiMajor;
    uint8_t apiMinor;
    bool osdCapable;
    bool rcCurrent;
    FcVersionFloors floors;

    FcLinkFacts()
        : state(FcState::Identifying), variant(FcVariant::Unknown), version(), apiMajor(0), apiMinor(0),
          osdCapable(false), rcCurrent(false), floors()
    {
    }
};
