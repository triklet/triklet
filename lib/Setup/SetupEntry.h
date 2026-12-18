#pragma once

#include <stdint.h>

#include "ArmedReading.h"

enum class SetupAuthority : uint8_t
{
    LocalButton,
    HostCommand,
    TransmitterGesture,
};

enum class SetupRejection : uint8_t
{
    Armed,
    NoFc,
    Late,
};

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
    uint32_t capturedMs;
    SetupAuthority authority;
    EntryReading reading;
};

struct SetupOutcome
{
    bool accepted;
    SetupRejection reason;
};

class SetupEntry
{
public:
    static const uint32_t kWindowMs = 60000;

    static const uint32_t kLocalBoundMs = 2000;

    enum class State : uint8_t
    {
        NotBegun,
        Eligible,
        Validating,
        Accepted,
        Locked,
    };

    SetupEntry();

    void begin(uint32_t now);

    bool capture(SetupAuthority a, uint32_t now);

    bool takeReadingRequest(uint32_t &deadline);

    void reading(ArmedReading r, bool fcIdentified, uint32_t now);

    void update(uint32_t now, bool fcIdentified, bool gestureInProgress);

    bool takeOutcome(SetupOutcome &out);

    State state() const { return state_; }

    bool gestureMayRun() const
    {
        return state_ == State::Eligible || state_ == State::Validating;
    }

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
    bool readingOwed_;
    bool outcomeReady_;
    SetupOutcome outcome_;
    EntryRecord record_;
    uint32_t dropped_;
};
