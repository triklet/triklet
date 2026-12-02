#pragma once

#include <stddef.h>
#include <stdint.h>

#include "TargetScan.h"
#include "Updater.h"

// A firmware update: receive into the inactive slot, compare the target the
// image names, finish through the updater only for this hardware's image or on
// the user's confirmation, restart.

enum class UpdateState : uint8_t
{
    Idle,
    Receiving,
    Warning, // held: written, not selected, waiting for the user
    Failed,
    Selected, // the restart follows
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

// What the page is shown. Copied whole between tasks.
struct UpdateStatus
{
    static const uint8_t kReasonChars = 47;

    UpdateState state;
    // Failed: why, as updateFailureName() spells it; the page words it.
    char reason[kReasonChars + 1];
    // Warning: the target the image names, "" when none was read.
    char candidate[TargetScan::kNameChars + 1];
    // Warning, Selected: what would start is ExpressLRS.
    bool expressLrs;
    // An ExpressLRS image for this hardware installs with no prompt; stamped
    // where the status is published.
    bool restore;

    UpdateStatus()
        : state(UpdateState::Idle), reason(), candidate(), expressLrs(false), restore(false) {}
};

class UpdateTransaction
{
public:
    UpdateTransaction(const TargetPattern *patterns, uint8_t count);

    // False when the updater would not open the slot (the status says why). A
    // candidate held on a warning is given up first; a transfer or restart
    // under way is left alone and the caller answers busy.
    bool begin();

    void data(const uint8_t *bytes, size_t len);

    // An image naming this hardware is completed at once; any other waits on
    // the warning.
    void end();

    // The connection ended first.
    void interrupted();

    // The warning's two answers. Neither does anything in another state.
    void confirm();
    void cancel();

    const UpdateStatus &status() const { return status_; }

    // Warning is the one busy state a new upload is admitted in: begin() gives
    // the candidate up and starts over.
    bool holdsCandidate() const { return status_.state == UpdateState::Warning; }

    // The session is this update's: nothing else may start.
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
    bool any_; // a byte of this upload has been written
};
