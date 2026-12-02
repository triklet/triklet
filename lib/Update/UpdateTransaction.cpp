#include "UpdateTransaction.h"

#include <stdio.h>

UpdateTransaction::UpdateTransaction(const TargetPattern *patterns, uint8_t count)
    : scan_(patterns, count), status_(), any_(false)
{
}

bool UpdateTransaction::begin()
{
    if (status_.state == UpdateState::Receiving || status_.state == UpdateState::Selected)
    {
        return false;
    }
    if (status_.state == UpdateState::Warning)
    {
        updaterAbort();
    }
    status_ = UpdateStatus();
    scan_.reset();
    any_ = false;
    if (!updaterBegin())
    {
        fail(updaterFailure());
        return false;
    }
    status_.state = UpdateState::Receiving;
    return true;
}

void UpdateTransaction::data(const uint8_t *bytes, size_t len)
{
    if (status_.state != UpdateState::Receiving)
    {
        return;
    }
    if (!updaterWrite(bytes, len))
    {
        fail(updaterFailure());
        return;
    }
    scan_.feed(bytes, len);
    any_ = any_ || len > 0;
}

void UpdateTransaction::end()
{
    if (status_.state != UpdateState::Receiving)
    {
        return;
    }
    if (!any_)
    {
        // The updater is never asked to complete it.
        fail(UpdateFailure::Empty);
        return;
    }
    status_.expressLrs = scan_.expressLrs();
    if (scan_.matches())
    {
        complete();
        return;
    }
    snprintf(status_.candidate, sizeof status_.candidate, "%s", scan_.name());
    status_.state = UpdateState::Warning;
}

void UpdateTransaction::interrupted()
{
    if (status_.state == UpdateState::Receiving)
    {
        fail(UpdateFailure::Interrupted);
    }
}

void UpdateTransaction::confirm()
{
    if (status_.state == UpdateState::Warning)
    {
        complete();
    }
}

void UpdateTransaction::cancel()
{
    if (status_.state == UpdateState::Warning)
    {
        updaterAbort();
        status_ = UpdateStatus();
    }
}

void UpdateTransaction::complete()
{
    if (!updaterFinish())
    {
        fail(updaterFailure());
        return;
    }
    // The warning's name goes; whose image it is stays, for the restart's wording.
    status_.candidate[0] = 0;
    status_.state = UpdateState::Selected;
}

// The reason is read before the abort, which clears the updater's own.
void UpdateTransaction::fail(UpdateFailure why)
{
    status_ = UpdateStatus();
    snprintf(status_.reason, sizeof status_.reason, "%s", updateFailureName(why));
    status_.state = UpdateState::Failed;
    updaterAbort();
}
