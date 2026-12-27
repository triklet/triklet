#include "Pairing.h"

#include "CameraBond.h"
#include "CameraScan.h"
#include "PairPersist.h"

Pairing::Pairing(CameraSet &set, CameraDrivers &drivers, ActiveCamera &active, CameraScan &scan)
    : set_(set), drivers_(drivers), active_(active), scan_(scan),
      phaseDriver_(nullptr), phase_(Phase::Idle), phaseStartMs_(0), record_(), releasedSlot_(0), releasedHeld_(false),
      result_(PairingOutcome::None)
{
}

PairingStart Pairing::start(const DiscoveryCandidate &candidate, uint32_t now)
{
    if (busy())
    {
        return PairingStart::Busy;
    }
    if (set_.full())
    {
        result_ = PairingOutcome::SetFull;
        return PairingStart::SetFull;
    }
    if (cameraPairingWouldReplaceSet())
    {
        return PairingStart::SetUnread;
    }

    CameraRecord r;
    r.model = candidate.identity.model;
    r.bondLen = candidate.bond.pack(r.bond);
    CameraDriver *binding = drivers_.forRecord(r);
    if (binding == nullptr)
    {
        return PairingStart::NotServed;
    }
    if (!cameraMakeRoomForBond(r))
    {
        return PairingStart::KeyStoreFull;
    }

    releasedSlot_ = active_.activeSlot();
    CameraDriver *heldDriver = active_.driver();
    releasedHeld_ = heldDriver != nullptr && heldDriver->linkState() != CameraLinkState::Idle;
    if (releasedHeld_)
    {
        heldDriver->disconnect();
    }
    if (heldDriver != nullptr)
    {
        CameraLinkEvent stale;
        while (heldDriver->takeLinkEvent(stale))
        {
        }
    }
    if (binding != heldDriver)
    {
        CameraLinkEvent stale;
        while (binding->takeLinkEvent(stale))
        {
        }
    }

    record_ = r;
    phaseDriver_ = binding;
    phase_ = Phase::Binding;
    phaseStartMs_ = now;
    result_ = PairingOutcome::None;
    scan_.beginPairing();
    binding->bind(record_, now);
    return PairingStart::Started;
}

void Pairing::update(uint32_t now)
{
    if (!busy())
    {
        return;
    }
    drivers_.updateAll(now);

    CameraLinkEvent ev;
    while (busy() && phaseDriver_ != nullptr && phaseDriver_->takeLinkEvent(ev))
    {
        const bool connected = ev == CameraLinkEvent::Connected;
        if (phase_ != Phase::Restoring)
        {
            if (connected)
            {
                persist(now);
            }
            else
            {
                bindFailed(PairingOutcome::BindFailed, now);
            }
        }
        else
        {
            finish();
        }
    }

    if (!busy())
    {
        return;
    }

    if (phase_ == Phase::Binding && phaseDriver_->awaitingApproval())
    {
        phase_ = Phase::Approving;
        phaseStartMs_ = now;
    }

    const uint32_t bound = phase_ == Phase::Approving   ? kApprovalWaitMs
                           : phase_ == Phase::Restoring ? kRestoreBoundMs
                                                        : kBindBoundMs;
    if (now - phaseStartMs_ < bound)
    {
        return;
    }
    phaseDriver_->disconnect();
    if (phase_ == Phase::Restoring)
    {
        finish();
    }
    else
    {
        bindFailed(PairingOutcome::BindTimeout, now);
    }
}

void Pairing::persist(uint32_t now)
{
    if (phaseDriver_->heldModelUnlisted())
    {
        phaseDriver_->disconnect();
        bindFailed(PairingOutcome::UnsupportedModel, now);
        return;
    }
    record_.slot = set_.freeSlot();
    const CameraModel reported = phaseDriver_->heldModel();
    if (reported != CameraModel::Unknown)
    {
        record_.model = reported;
    }
    if (!cameraPersistPaired(record_))
    {
        phaseDriver_->disconnect();
        bindFailed(PairingOutcome::BindFailed, now);
        return;
    }

    set_.add(record_.model, record_.bond, record_.bondLen, record_.cameraName, record_.osdName);
    scan_.endPairing();
    result_ = PairingOutcome::Paired;
    active_.adopt(record_.slot);
    phaseDriver_ = nullptr;
    phase_ = Phase::Idle;
}

void Pairing::bindFailed(PairingOutcome outcome, uint32_t now)
{
    scan_.endPairing();
    result_ = outcome;
    cameraReleaseBond(record_);

    const CameraRecord *previous = set_.bySlot(releasedSlot_);
    CameraDriver *restoring =
        previous == nullptr ? nullptr : drivers_.forRecord(*previous);
    if (restoring == nullptr)
    {
        phaseDriver_ = nullptr;
        phase_ = Phase::Idle;
        return;
    }
    if (active_.lazy() && !releasedHeld_)
    {
        finish();
        return;
    }
    phaseDriver_ = restoring;
    phase_ = Phase::Restoring;
    phaseStartMs_ = now;
    restoring->connect(*previous, now, false);
}

void Pairing::finish()
{
    active_.adopt(releasedSlot_);
    phaseDriver_ = nullptr;
    phase_ = Phase::Idle;
}
