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

    CameraRecord r;
    r.model = candidate.identity.model;
    r.bondLen = candidate.bond.pack(r.bond);
    // The candidate's model chooses the driver that binds it;
    // a model no driver here serves, or none named, is refused before
    // anything is disconnected.
    CameraDriver *binding = drivers_.forRecord(r);
    if (binding == nullptr)
    {
        return PairingStart::NotServed;
    }
    // Likewise a bind whose key the bridge would have nowhere to keep, which
    // the stack refuses only once the held camera is gone (BleCentral's store
    // handler).
    if (!cameraMakeRoomForBond(r))
    {
        return PairingStart::KeyStoreFull;
    }

    // Releasing: the bind needs the one connection. The camera is
    // sent nothing (a recording keeps running), and what the link still had
    // queued is the old camera's, not the bind's. Released through the driver
    // that holds it, which need not be the binding one.
    releasedSlot_ = active_.activeSlot();
    CameraDriver *heldDriver = active_.driver();
    // A failed bind puts the camera back as it was; one not held (in
    // standby, or offline) is not dialled back, which could wake it.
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
    // And the binding driver's own queue, if a previous bind left an event in
    // it.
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
    // bind(), not connect(): a driver may wait for the owner's
    // approval only here; connect() in RUN treats "approval required" as a lost
    // link.
    binding->bind(record_, now);
    return PairingStart::Started;
}

void Pairing::update(uint32_t now)
{
    if (!busy())
    {
        return;
    }
    // Every driver: the camera released at start may be another driver's, and
    // an unfinished disconnect holds the radio the bind wants (the
    // SETUP_PAIRING policy).
    drivers_.updateAll(now);

    CameraLinkEvent ev;
    while (busy() && phaseDriver_ != nullptr && phaseDriver_->takeLinkEvent(ev))
    {
        const bool connected = ev == CameraLinkEvent::Connected;
        if (phase_ != Phase::Restoring)
        {
            // Binding or Approving: a driver raises Connected when the bind is
            // complete, for an owner-approved camera when the approval lands.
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
            // Restoring: answered or not, the released camera is active again;
            // ActiveCamera reconnects it.
            finish();
        }
    }

    // The event loop above may have ended the bind.
    if (!busy())
    {
        return;
    }

    // The camera asking its owner is a phase change: it restarts the
    // clock against the 30 s approval wait.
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
    // A model this release does not list is not supported, and pairing refuses
    // it rather than storing the model it was placed at.
    if (phaseDriver_->heldModelUnlisted())
    {
        phaseDriver_->disconnect();
        bindFailed(PairingOutcome::UnsupportedModel, now);
        return;
    }
    // The slot is chosen once, by the set's lowest-free rule; add() lands on
    // the same one.
    record_.slot = set_.freeSlot();
    // The camera's own word on its model refines the advertisement's.
    const CameraModel reported = phaseDriver_->heldModel();
    if (reported != CameraModel::Unknown)
    {
        record_.model = reported;
    }
    if (!cameraPersistPaired(record_))
    {
        // Not paired: the link goes, and bindFailed takes the bond after it.
        phaseDriver_->disconnect();
        bindFailed(PairingOutcome::BindFailed, now);
        return;
    }

    // The in-memory set follows the commit, at the lowest priority.
    set_.add(record_.model, record_.bond, record_.bondLen, record_.cameraName, record_.osdName);
    scan_.endPairing();
    result_ = PairingOutcome::Paired;
    // The new camera stays active; the released one is not put back.
    active_.adopt(record_.slot);
    phaseDriver_ = nullptr;
    phase_ = Phase::Idle;
}

void Pairing::bindFailed(PairingOutcome outcome, uint32_t now)
{
    scan_.endPairing();
    result_ = outcome;
    // Whatever ended the bind, its link has been dropped or told to go; a bond
    // the stack made on the way is one no record names.
    cameraReleaseBond(record_);

    const CameraRecord *previous = set_.bySlot(releasedSlot_);
    CameraDriver *restoring =
        previous == nullptr ? nullptr : drivers_.forRecord(*previous);
    if (restoring == nullptr)
    {
        // Nothing was held, or nothing here serves it; ActiveCamera's rule runs
        // again over what remains.
        phaseDriver_ = nullptr;
        phase_ = Phase::Idle;
        return;
    }
    if (active_.lazy() && !releasedHeld_)
    {
        // It was not connected, so it is made active again without a
        // connection; ActiveCamera's table reads it from here.
        finish();
        return;
    }
    // Restoring: reconnect the released camera through its own driver.
    phaseDriver_ = restoring;
    phase_ = Phase::Restoring;
    phaseStartMs_ = now;
    restoring->connect(*previous, now, /*wakeFirst=*/false);
}

void Pairing::finish()
{
    active_.adopt(releasedSlot_);
    phaseDriver_ = nullptr;
    phase_ = Phase::Idle;
}
