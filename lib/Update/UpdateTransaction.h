#pragma once

#include <stddef.h>
#include <stdint.h>

#include "TargetScan.h"
#include "Updater.h"

enum class UpdateState : uint8_t
{
    Idle,
    Receiving,
    Warning,
    Failed,
    Selected,
};

inline const char *updateStateName(UpdateState s)
{
    switch (s)
    {
    case UpdateState::Idle:
        return "Idle";
    case UpdateState::Receiving:
        return "Receiving";
    case UpdateState::Warning:
        return "Warning";
    case UpdateState::Failed:
        return "Failed";
    case UpdateState::Selected:
        return "Selected";
    }
    return "?";
}

struct UpdateStatus
{
    static const uint8_t kReasonChars = 47;

    UpdateState state;
    char reason[kReasonChars + 1];
    char candidate[TargetScan::kNameChars + 1];
    bool expressLrs;
    bool restore;

    UpdateStatus()
        : state(UpdateState::Idle), reason(), candidate(), expressLrs(false), restore(false) {}
};

class UpdateTransaction
{
public:
    UpdateTransaction(const TargetPattern *patterns, uint8_t count);

    bool begin();

    void data(const uint8_t *bytes, size_t len);

    void end();

    void interrupted();

    void confirm();
    void cancel();

    const UpdateStatus &status() const { return status_; }

    bool holdsCandidate() const { return status_.state == UpdateState::Warning; }

    bool busy() const
    {
        return status_.state == UpdateState::Receiving || status_.state == UpdateState::Warning ||
               status_.state == UpdateState::Selected;
    }

private:
    void complete();
    void fail(UpdateFailure why);

    TargetScan scan_;
    UpdateStatus status_;
    bool any_;
};
