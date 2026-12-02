#pragma once

#include <stdint.h>

#include "ArmedReading.h"

// Whether a Setup request is admitted: the entry window, the validation bound
// and each source's arming rule. The caller fetches the armed reading from
// FcLink and enters SETUP on acceptance.

enum class SetupAuthority : uint8_t
{
    LocalButton,        // SetupButton
    HostCommand,        // BOOT_SETUP
    TransmitterGesture, // StickGesture
};

// Shown as SETUP:ARM, SETUP:NOFC, SETUP:LATE.
enum class SetupRejection : uint8_t
{
    Armed,
    NoFc,
    Late,
};

// What admitted a request. NoFc and Silent (no positive reading inside the
// bound) admit the button and the host command only.
enum class EntryReading : uint8_t
{
    Disarmed,
    NoFc,
    Silent,
};

inline const char *setupAuthorityName(SetupAuthority a)
{
    switch (a)
    {
    case SetupAuthority::LocalButton:
        return "LocalButton";
    case SetupAuthority::HostCommand:
        return "HostCommand";
    case SetupAuthority::TransmitterGesture:
        return "TransmitterGesture";
    }
    return "?";
}

inline const char *entryReadingName(EntryReading r)
{
    switch (r)
    {
    case EntryReading::Disarmed:
        return "Disarmed";
    case EntryReading::NoFc:
        return "NoFc";
    case EntryReading::Silent:
        return "Silent";
    }
    return "?";
}

struct EntryRecord
{
    uint32_t capturedMs; // since the window opened at RUN's start
    SetupAuthority authority;
    EntryReading reading;
};

struct SetupOutcome
{
    bool accepted;
    SetupRejection reason; // when not accepted
};

class SetupEntry
{
public:
    static const uint32_t kWindowMs = 60000;

    // Validation bound from capture for the button and the host command (the
    // FC identification window); the gesture's is the window itself.
    static const uint32_t kLocalBoundMs = 2000;

    enum class State : uint8_t
    {
        NotBegun,
        Eligible,
        Validating,
        Accepted,
        Locked, // until the next application start
    };

    SetupEntry();

    // At RUN on every start, whatever the reset reason.
    void begin(uint32_t now);

    // After the window: rejected LATE. During another's validation: dropped
    // and counted. After an acceptance: ignored. False when too late.
    bool capture(SetupAuthority a, uint32_t now);

    // Once per capture: the deadline for the one reading asked of FcLink.
    bool takeReadingRequest(uint32_t &deadline);

    // fcIdentified separates NoFc from Silent. Ignored with none requested.
    void reading(ArmedReading r, bool fcIdentified, uint32_t now);

    // Closes the window and times out a pending reading (as UNKNOWN). A
    // gesture the close abandons is shown LATE.
    void update(uint32_t now, bool fcIdentified, bool gestureInProgress);

    bool takeOutcome(SetupOutcome &out);

    State state() const { return state_; }

    // StickGesture is fed only while a request could still be taken.
    bool gestureMayRun() const
    {
        return state_ == State::Eligible || state_ == State::Validating;
    }

    // False until accepted.
    bool record(EntryRecord &out) const;

    uint32_t droppedCaptures() const { return dropped_; }

private:
    bool windowOpen(uint32_t now) const { return now - openedAt_ < kWindowMs; }
    uint32_t bound() const;
    void resolve(ArmedReading r, bool fcIdentified, uint32_t now);
    void accept(EntryReading r);
    void reject(SetupRejection why, uint32_t now);

    State state_;
    uint32_t openedAt_;
    SetupAuthority authority_;
    uint32_t capturedAt_;
    bool readingOwed_; // the reading request, not yet taken
    bool outcomeReady_;
    SetupOutcome outcome_;
    EntryRecord record_;
    uint32_t dropped_;
};
