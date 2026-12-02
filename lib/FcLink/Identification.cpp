#include "Identification.h"

namespace
{

bool fourccIs(const char *s, const char *want)
{
    for (int i = 0; i < 4; i++)
    {
        if (s[i] != want[i])
            return false;
    }
    return true;
}

} // namespace

// Construction and re-detection after lost continuity are one definition:
// identify from nothing.
Identification::Identification(const FcVersionFloors &floors)
    : floors_(floors)
{
    redetected();
}

void Identification::beginAttempt(uint32_t now)
{
    if (!clockRunning_)
    {
        startedAt_ = now;
        clockRunning_ = true;
    }

    // Each attempt identifies from nothing: stitching answers across an FC
    // reboot would resolve an identity that never existed.
    haveApi_ = false;
    haveVariant_ = false;
    haveVersion_ = false;
}

Identification::Answer Identification::beginRequest(uint32_t now)
{
    // Nothing held means a sequence starts here; re-detection re-confirms
    // rather than caching a complete one. Held answers advance it, not a
    // request counter.
    if (complete() || (!haveApi_ && !haveVariant_ && !haveVersion_))
    {
        beginAttempt(now);
    }

    if (!haveApi_)
        return Answer::ApiVersion;
    if (!haveVariant_)
        return Answer::Variant;
    return Answer::Version;
}

void Identification::requestFailed()
{
    // Restart, not resume: the three answers must describe one FC.
    // The identification clock is untouched -- a failure is not evidence the
    // FC went away.
    haveApi_ = false;
    haveVariant_ = false;
    haveVersion_ = false;
}

void Identification::onApiVersion(uint8_t apiMajor, uint8_t apiMinor)
{
    apiMajor_ = apiMajor;
    apiMinor_ = apiMinor;
    haveApi_ = true;
    resolve();
}

void Identification::onVariant(const char fourcc[4])
{
    if (fourccIs(fourcc, "BTFL"))
        variant_ = FcVariant::Betaflight;
    else if (fourccIs(fourcc, "INAV"))
        variant_ = FcVariant::Inav;
    else
        variant_ = FcVariant::Other;

    haveVariant_ = true;
    resolve();
}

void Identification::onVersion(uint8_t major, uint8_t minor, uint8_t patch)
{
    version_.major = major;
    version_.minor = minor;
    version_.patch = patch;
    haveVersion_ = true;
    resolve();
}

void Identification::resolve()
{
    if (!complete())
    {
        return;
    }

    // The variant decides before the floor does.
    if (variant_ == FcVariant::Other)
    {
        state_ = FcState::UnsupportedVariant;
    }
    else if (!floors_.supports(variant_, version_))
    {
        state_ = FcState::UnsupportedVersion;
    }
    else
    {
        state_ = FcState::Supported;
    }
}

void Identification::tick(uint32_t now)
{
    // The identification clock: no complete identity in time enters
    // NotIdentified. Only the initial entry is on the clock.
    if (state_ != FcState::Identifying || !clockRunning_)
    {
        return;
    }
    if ((int32_t)(now - startedAt_) >= (int32_t)kCompletionMs)
    {
        state_ = FcState::NotIdentified;
    }
}

void Identification::redetected()
{
    state_ = FcState::Identifying;
    variant_ = FcVariant::Unknown;
    version_ = FcVersion();
    apiMajor_ = 0;
    apiMinor_ = 0;
    haveApi_ = false;
    haveVariant_ = false;
    haveVersion_ = false;
    clockRunning_ = false;
    startedAt_ = 0;
}
