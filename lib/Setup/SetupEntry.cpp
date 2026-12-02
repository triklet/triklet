#include "SetupEntry.h"

SetupEntry::SetupEntry()
    : state_(State::NotBegun), openedAt_(0), authority_(SetupAuthority::LocalButton),
      capturedAt_(0), readingOwed_(false), outcomeReady_(false),
      outcome_{false, SetupRejection::Late},
      record_{0, SetupAuthority::LocalButton, EntryReading::Silent}, dropped_(0)
{
}

void SetupEntry::begin(uint32_t now)
{
    *this = SetupEntry();
    state_ = State::Eligible;
    openedAt_ = now;
}

bool SetupEntry::capture(SetupAuthority a, uint32_t now)
{
    switch (state_)
    {
    case State::NotBegun:
        return false;

    case State::Accepted:
        return true;

    case State::Validating:
        dropped_++;
        return true;

    case State::Eligible:
        if (!windowOpen(now))
        {
            break;
        }
        state_ = State::Validating;
        authority_ = a;
        capturedAt_ = now;
        readingOwed_ = true;
        return true;

    case State::Locked:
        break;
    }
    reject(SetupRejection::Late, now);
    return false;
}

bool SetupEntry::takeReadingRequest(uint32_t &deadline)
{
    if (!readingOwed_)
    {
        return false;
    }
    readingOwed_ = false;
    deadline = capturedAt_ + bound();
    return true;
}

void SetupEntry::reading(ArmedReading r, bool fcIdentified, uint32_t now)
{
    // A reading nobody asked for cannot be this request's.
    if (state_ != State::Validating || readingOwed_)
    {
        return;
    }
    resolve(r, fcIdentified, now);
}

void SetupEntry::update(uint32_t now, bool fcIdentified, bool gestureInProgress)
{
    if (state_ == State::Validating && now - capturedAt_ >= bound())
    {
        readingOwed_ = false;
        resolve(ArmedReading::Unknown, fcIdentified, now);
    }
    if (state_ == State::Eligible && !windowOpen(now))
    {
        state_ = State::Locked;
        if (gestureInProgress)
        {
            reject(SetupRejection::Late, now);
        }
    }
}

bool SetupEntry::takeOutcome(SetupOutcome &out)
{
    if (!outcomeReady_)
    {
        return false;
    }
    out = outcome_;
    outcomeReady_ = false;
    return true;
}

bool SetupEntry::record(EntryRecord &out) const
{
    if (state_ != State::Accepted)
    {
        return false;
    }
    out = record_;
    return true;
}

uint32_t SetupEntry::bound() const
{
    return authority_ == SetupAuthority::TransmitterGesture ? kWindowMs : kLocalBoundMs;
}

void SetupEntry::resolve(ArmedReading r, bool fcIdentified, uint32_t now)
{
    // ARMED rejects every authority, DISARMED admits
    // every authority, and anything else admits only an act at the aircraft.
    if (r == ArmedReading::Armed)
    {
        reject(SetupRejection::Armed, now);
    }
    else if (r == ArmedReading::Disarmed)
    {
        accept(EntryReading::Disarmed);
    }
    else if (authority_ != SetupAuthority::TransmitterGesture)
    {
        accept(fcIdentified ? EntryReading::Silent : EntryReading::NoFc);
    }
    else
    {
        reject(SetupRejection::NoFc, now);
    }
}

void SetupEntry::accept(EntryReading r)
{
    state_ = State::Accepted;
    record_ = {capturedAt_ - openedAt_, authority_, r};
    outcome_ = {true, SetupRejection::Late};
    outcomeReady_ = true;
}

void SetupEntry::reject(SetupRejection why, uint32_t now)
{
    // Back to Eligible while the window is open, else Locked.
    state_ = windowOpen(now) ? State::Eligible : State::Locked;
    outcome_ = {false, why};
    outcomeReady_ = true;
}
