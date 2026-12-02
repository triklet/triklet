#include "ActiveCamera.h"

#include "CameraProfile.h"

ActiveCamera::ActiveCamera(CameraSet &set, CameraDrivers &drivers, const Config &cfg)
    : set_(set), drivers_(drivers), driver_(nullptr), activeSlot_(0),
      backoff_(cfg.backoffBaseMs, cfg.backoffCeilingMs), bootListenMs_(cfg.bootListenMs),
      listenStartMs_(0), started_(false), listenBegun_(false), listened_(false), wakeHoldMs_(cfg.wakeHoldMs), lastNow_(0), pendingAt_(0), lostAt_(0), lazy_(false),
      carried_(Carried::None), awaitHeard_(false), quiet_(false), wakeOwed_(false), unanswered_(false),
      roundArmed_(false), roundNext_(0), broadcastLive_(false), broadcastEnds_(0), wakeSpent_(false)
{
}

CameraDriver *ActiveCamera::driverForSlot(uint8_t slot) const
{
    const CameraRecord *r = set_.bySlot(slot);
    return r == nullptr ? nullptr : drivers_.forRecord(*r);
}

void ActiveCamera::begin()
{
    activeSlot_ = 0;
    driver_ = nullptr;
    backoff_.reset();
    started_ = true;
    listenBegun_ = false;
    listened_ = false;
    resetLazy();
    wakeSpent_ = false; // the power-up's selection is still to come
    roundArmed_ = false;
    roundNext_ = 0;
    broadcastLive_ = false;
}

bool ActiveCamera::listenOver(uint32_t now)
{
    if (listened_)
    {
        return true;
    }
    if (!listenBegun_)
    {
        listenBegun_ = true;
        listenStartMs_ = now;
    }
    // Until the choice can no longer change, or the listening bound. A camera no
    // driver here serves is never selected, so never waited for.
    const uint32_t elapsed = now - listenStartMs_;
    listened_ = elapsed >= bootListenMs_ || set_.choiceSettledWithin(elapsed, now, &drivers_);
    if (listened_)
    {
        // The round, with the lazy start on or off. The
        // listening period is the hold before its first broadcast.
        roundArmed_ = true;
    }
    return listened_;
}

void ActiveCamera::stepRound(uint32_t now)
{
    if (!roundArmed_ || quiet_ || broadcasting(now))
    {
        return;
    }
    // A broadcast begun now would not end inside the detection window, nor would any after it.
    if (set_.windowLeftMs(now) < kWakeBroadcastMs)
    {
        roundArmed_ = false;
        return;
    }
    // Before the selection only a camera that could change it is woken; the
    // round waits at the choice's rank and goes on once the selection is made.
    const uint8_t limit = activeSlot_ == 0 ? set_.choose(&drivers_).rank : set_.count();
    // Heard is judged at the camera's turn.
    while (roundNext_ < limit)
    {
        const CameraRecord *r = set_.byPriority(roundNext_++);
        CameraDriver *d = set_.wakeCandidate(*r, &drivers_) ? drivers_.forRecord(*r) : nullptr;
        if (d != nullptr && d->wake(*r, now))
        {
            set_.markWoken(*r, now);
            broadcastFrom(now);
            return;
        }
    }
    if (roundNext_ >= set_.count())
    {
        roundArmed_ = false;
    }
}

bool ActiveCamera::awaitingWakes(uint8_t rank, uint32_t now) const
{
    // The window's close ends the wait in any case.
    if (!set_.windowOpen(now))
    {
        return false;
    }
    for (uint8_t i = 0; i < rank; i++)
    {
        const CameraRecord *r = set_.byPriority(i);
        if (!set_.wakeCandidate(*r, &drivers_))
        {
            continue; // heard, or never woken: nothing to wait for
        }
        if (set_.wokenWithin(*r, wakeHoldMs_, now))
        {
            return true; // its answer may still come (within the wake answer time)
        }
        // Woken longer ago than that, it is absent for this selection.
        if (!set_.wokenByBridge(*r) && roundArmed_ && i >= roundNext_)
        {
            return true; // its broadcast is still to come
        }
    }
    return false;
}

bool ActiveCamera::wantsActiveReadiness() const
{
    // The RUN_LISTEN scan policy, and the whole of what raises it.
    //
    // Only while listening: once listened_ the window is over and the policy
    // does not re-open it. Only before a camera is selected: a late selection
    // can happen in flight and keeps the passive scan, since this buys a
    // convenience rather than a capability. And only where the set needs it, so
    // a GoPro-only bridge never transmits at all.
    return listening() && activeSlot_ == 0 && set_.needsActiveReadiness(&drivers_);
}

void ActiveCamera::update(uint32_t now)
{
    if (!started_)
    {
        return;
    }
    // Every driver in the image: one just left has a disconnect to finish and
    // mail to drain, and a driver never pumped never finishes.
    drivers_.updateAll(now);
    // The detection window opens with the first pass and is fed by
    // every pass until it closes, before the selection made over what it found.
    set_.observe(now);

    lastNow_ = now;

    CameraLinkEvent ev;
    while (driver_ != nullptr && driver_->takeLinkEvent(ev))
    {
        if (ev == CameraLinkEvent::Connected)
        {
            backoff_.reset();
            awaitHeard_ = false;
            unanswered_ = false;
            wakeSpent_ = true; // connected for the pilot: the bridge's wake is behind it
        }
        else
        {
            // Failed or Lost: the same camera again, under the reconnect
            // backoff.
            backoff_.failed(now);
            linkGone(now);
            // A lost link is an occasion for the wake; a failed dial is
            // not, so the backoff's attempts only listen. Under the lazy start
            // a lost link stands by, and a failed one reads offline.
            if (ev == CameraLinkEvent::Lost)
            {
                wakeOwed_ = true;
            }
            else
            {
                unanswered_ = true;
            }
        }
    }
    // The carried press waits 10 s from the edge, connect or not, so
    // this sits ahead of the return below that a dial in flight takes.
    if (pendingRecord() && now - pendingAt_ >= wakeHoldMs_)
    {
        carried_ = Carried::None;
    }

    // Beside the active camera's link, whatever it is doing.
    stepRound(now);

    if (quiet_ || linkState() != CameraLinkState::Idle || !backoff_.due(now))
    {
        return;
    }

    if (activeSlot_ == 0)
    {
        if (!listenOver(now))
        {
            return;
        }
        // Eligibility is asked here, not left to a driver's refusal, which
        // selection cannot see: it would pick the same unservable camera every
        // pass and starve a servable one below it.
        const CameraSet::Choice choice = set_.choose(&drivers_);
        // A camera ranked awake is the choice at once; otherwise the
        // choice waits on the wakes that could change it, connecting nothing.
        if (!choice.awake && awaitingWakes(choice.rank, now))
        {
            return;
        }
        if (choice.record == nullptr)
        {
            backoff_.hold(now); // nothing to select; look again, never spin
            return;
        }
        activeSlot_ = choice.record->slot;
        driver_ = drivers_.forRecord(*choice.record);
        wakeOwed_ = true; // It becomes active
    }

    const CameraRecord *target = set_.bySlot(activeSlot_);
    if (target == nullptr)
    {
        // The record went without clearActive(); select again next pass.
        activeSlot_ = 0;
        driver_ = nullptr;
        return;
    }
    if (driver_ == nullptr)
    {
        // An adopted slot, or a record whose model changed under a restore;
        // selection would not have offered it.
        driver_ = drivers_.forRecord(*target);
        if (driver_ == nullptr)
        {
            activeSlot_ = 0;
            return;
        }
    }
    // A camera the bridge woke that has since fallen silent, heard
    // again, was woken by the pilot.
    if (lazy_ && !wakeSpent_ && set_.wokenByBridge(*target) && notHeard(set_.seenReading(*target, now), now))
    {
        wakeSpent_ = true;
    }
    // The table decides whether this connect happens; a carried press
    // always dials, since waking the camera is what the pilot asked.
    if (lazy_ && !pendingRecord() && idleReading(*target, now) != LazyState::None)
    {
        return;
    }
    dial(*target, now);
}

bool ActiveCamera::wakeFirst(const CameraRecord &r, uint32_t now) const
{
    if (!wakesByBroadcast(r.model) || !notHeard(set_.seenReading(r, now), now))
    {
        return false;
    }
    // Under the lazy start only a carried Record press wakes.
    return lazy_ ? pendingRecord() : wakeOwed_;
}

void ActiveCamera::dial(const CameraRecord &r, uint32_t now)
{
    const bool wake = wakeFirst(r, now);
    if (wake && broadcasting(now))
    {
        return;
    }
    if (wake)
    {
        broadcastFrom(now);
    }
    wakeOwed_ = false;
    driver_->connect(r, now, wake);
}

ActiveCamera::LazyState ActiveCamera::idleReading(const CameraRecord &r, uint32_t now) const
{
    const SeenTable::Reading seen = set_.seenReading(r, now);
    // A camera that wakes by broadcast is silent asleep, so not heard
    // is standby, not offline; heard, it is awake. Offline only when a connect
    // to it failed and it has not been heard since. Heard because the bridge
    // woke it is standby too: the pilot left it asleep.
    if (wakesByBroadcast(r.model))
    {
        if (unanswered_ && olderThanLoss(seen.msSinceHeard, now))
        {
            return LazyState::Unheard;
        }
        if (notHeard(seen, now) || (set_.wokenByBridge(r) && !wakeSpent_))
        {
            return LazyState::Standby;
        }
        return LazyState::None;
    }
    // Unheard: a link-less camera's liveness is its advertising. A connected
    // camera does not advertise, so this is never asked of one; its link and
    // the camera truth's ageing answer instead.
    if (CameraSet::unheard(seen))
    {
        return LazyState::Unheard;
    }
    // After a loss only evidence newer than it counts: the readiness the camera
    // advertised before it was connected says nothing about now. A protocol
    // that cannot say asleep has only its advertising for evidence.
    const bool readable = advertisesReadiness(r.model);
    if (awaitHeard_ && olderThanLoss(readable ? seen.msSinceKnown : seen.msSinceHeard, now))
    {
        return LazyState::Unheard;
    }
    if (!readable)
    {
        return LazyState::None; // connected as without the lazy start
    }
    // Asleep, or never read (a Nano heard only by a passive scan): standby.
    // Only a reading of awake is dialled, since a dial can wake the camera.
    return seen.known == CameraReadiness::Awake ? LazyState::None : LazyState::Standby;
}

ActiveCamera::LazyState ActiveCamera::withheld(uint32_t now) const
{
    // The quiet withholds nothing by the table; it is the update's to report.
    if (quiet_ || !lazy_ || activeSlot_ == 0 || linkState() != CameraLinkState::Idle)
    {
        return LazyState::None;
    }
    const CameraRecord *r = set_.bySlot(activeSlot_);
    return r == nullptr ? LazyState::None : idleReading(*r, now);
}

ActiveCamera::LazyState ActiveCamera::lazyState() const
{
    // A carried press exists only under the lazy start.
    return pendingRecord() && activeSlot_ != 0 ? LazyState::Waking : withheld(lastNow_);
}

bool ActiveCamera::wakeForRecord(uint32_t now)
{
    return carry(now, Carried::Edge);
}

bool ActiveCamera::wakeForTrigger(uint32_t now)
{
    return carry(now, Carried::Trigger);
}

bool ActiveCamera::carry(uint32_t now, Carried press)
{
    // Not withheld: the table is about to connect it, or nothing is held.
    if (driver_ == nullptr || pendingRecord() || withheld(now) == LazyState::None)
    {
        return false;
    }
    carried_ = press;
    pendingAt_ = now;
    // The pilot asked for this connect: the reconnect backoff spaces the
    // bridge's own attempts, and a backoff left by an earlier failure would
    // eat the 10 s.
    backoff_.reset();
    return true;
}

void ActiveCamera::setQuiet(bool quiet, uint32_t now)
{
    if (quiet == quiet_)
    {
        return;
    }
    quiet_ = quiet;
    if (!quiet)
    {
        // As at runtime: dialled at once, or read by the table under the
        // lazy start.
        backoff_.reset();
        return;
    }
    carried_ = Carried::None;
    if (linkState() == CameraLinkState::Idle)
    {
        return;
    }
    // The driver's disconnect raises no event: this is not a loss. What the
    // camera advertised before it was connected says nothing about it now.
    driver_->disconnect();
    linkGone(now);
}

void ActiveCamera::linkGone(uint32_t now)
{
    carried_ = Carried::None;
    awaitHeard_ = true;
    lostAt_ = now;
}

void ActiveCamera::adopt(uint8_t slot)
{
    activeSlot_ = slot;
    driver_ = driverForSlot(slot);
    backoff_.reset();
    started_ = true;
    listened_ = true;
    // A press carried for the camera a bind released is not this one's.
    resetLazy();
}

void ActiveCamera::clearActive()
{
    if (driver_ != nullptr && driver_->linkState() != CameraLinkState::Idle)
    {
        driver_->disconnect();
    }
    activeSlot_ = 0;
    driver_ = nullptr;
    backoff_.reset();
    resetLazy();
}

void ActiveCamera::switchCamera(uint32_t now)
{
    // A Switch Camera press drops a carried press, the one it belonged to.
    carried_ = Carried::None;
    // Switch Camera acts on the active camera; with none selected there is
    // nothing to switch from. A quiet radio dials nothing.
    if (quiet_ || activeSlot_ == 0)
    {
        return;
    }
    const CameraRecord *next = set_.nextDetectedAfter(activeSlot_, &drivers_);
    if (next == nullptr)
    {
        // No other camera is detected: the press is a no-op, the connection is
        // kept and the OSD is unchanged.
        return;
    }
    CameraDriver *nextDriver = drivers_.forRecord(*next);
    if (nextDriver == nullptr)
    {
        return; // nextDetectedAfter was asked the same question; belt and braces
    }

    // Disconnect the active camera, sending it nothing (a recording keeps
    // running), then directed-connect the next; never a scan. The two may be
    // different drivers, so the one being left drops first: the bridge holds
    // one camera connection at a time.
    if (driver_ != nullptr)
    {
        driver_->disconnect();
    }
    activeSlot_ = next->slot;
    driver_ = nextDriver;
    backoff_.reset();
    resetLazy();
    wakeOwed_ = true; // It becomes active
    if (lazy_)
    {
        // The camera landed on is read by the table on the next pass:
        // awake connects, asleep stands by, unheard is offline. Never woken.
        return;
    }
    // At once; where a broadcast is in the air, the next pass dials it.
    dial(*next, now);
}
