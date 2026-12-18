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
    wakeSpent_ = false;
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
    const uint32_t elapsed = now - listenStartMs_;
    listened_ = elapsed >= bootListenMs_ || set_.choiceSettledWithin(elapsed, now, &drivers_);
    if (listened_)
    {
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
    if (set_.windowLeftMs(now) < kWakeBroadcastMs)
    {
        roundArmed_ = false;
        return;
    }
    const uint8_t limit = activeSlot_ == 0 ? set_.choose(&drivers_).rank : set_.count();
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
    if (!set_.windowOpen(now))
    {
        return false;
    }
    for (uint8_t i = 0; i < rank; i++)
    {
        const CameraRecord *r = set_.byPriority(i);
        if (!set_.wakeCandidate(*r, &drivers_))
        {
            continue;
        }
        if (set_.wokenWithin(*r, wakeHoldMs_, now))
        {
            return true;
        }
        if (!set_.wokenByBridge(*r) && roundArmed_ && i >= roundNext_)
        {
            return true;
        }
    }
    return false;
}

bool ActiveCamera::wantsActiveReadiness() const
{
    return listening() && activeSlot_ == 0 && set_.needsActiveReadiness(&drivers_);
}

void ActiveCamera::update(uint32_t now)
{
    if (!started_)
    {
        return;
    }
    drivers_.updateAll(now);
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
            wakeSpent_ = true;
        }
        else
        {
            backoff_.failed(now);
            linkGone(now);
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
    if (pendingRecord() && now - pendingAt_ >= wakeHoldMs_)
    {
        carried_ = Carried::None;
    }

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
        const CameraSet::Choice choice = set_.choose(&drivers_);
        if (!choice.awake && awaitingWakes(choice.rank, now))
        {
            return;
        }
        if (choice.record == nullptr)
        {
            backoff_.hold(now);
            return;
        }
        activeSlot_ = choice.record->slot;
        driver_ = drivers_.forRecord(*choice.record);
        wakeOwed_ = true;
    }

    const CameraRecord *target = set_.bySlot(activeSlot_);
    if (target == nullptr)
    {
        activeSlot_ = 0;
        driver_ = nullptr;
        return;
    }
    if (driver_ == nullptr)
    {
        driver_ = drivers_.forRecord(*target);
        if (driver_ == nullptr)
        {
            activeSlot_ = 0;
            return;
        }
    }
    if (lazy_ && !wakeSpent_ && set_.wokenByBridge(*target) && notHeard(set_.seenReading(*target, now), now))
    {
        wakeSpent_ = true;
    }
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
    if (CameraSet::unheard(seen))
    {
        return LazyState::Unheard;
    }
    const bool readable = advertisesReadiness(r.model);
    if (awaitHeard_ && olderThanLoss(readable ? seen.msSinceKnown : seen.msSinceHeard, now))
    {
        return LazyState::Unheard;
    }
    if (!readable)
    {
        return LazyState::None;
    }
    return seen.known == CameraReadiness::Awake ? LazyState::None : LazyState::Standby;
}

ActiveCamera::LazyState ActiveCamera::withheld(uint32_t now) const
{
    if (quiet_ || !lazy_ || activeSlot_ == 0 || linkState() != CameraLinkState::Idle)
    {
        return LazyState::None;
    }
    const CameraRecord *r = set_.bySlot(activeSlot_);
    return r == nullptr ? LazyState::None : idleReading(*r, now);
}

ActiveCamera::LazyState ActiveCamera::lazyState() const
{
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
    if (driver_ == nullptr || pendingRecord() || withheld(now) == LazyState::None)
    {
        return false;
    }
    carried_ = press;
    pendingAt_ = now;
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
        backoff_.reset();
        return;
    }
    carried_ = Carried::None;
    if (linkState() == CameraLinkState::Idle)
    {
        return;
    }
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
    carried_ = Carried::None;
    if (quiet_ || activeSlot_ == 0)
    {
        return;
    }
    const CameraRecord *next = set_.nextDetectedAfter(activeSlot_, &drivers_);
    if (next == nullptr)
    {
        return;
    }
    CameraDriver *nextDriver = drivers_.forRecord(*next);
    if (nextDriver == nullptr)
    {
        return;
    }

    if (driver_ != nullptr)
    {
        driver_->disconnect();
    }
    activeSlot_ = next->slot;
    driver_ = nextDriver;
    backoff_.reset();
    resetLazy();
    wakeOwed_ = true;
    if (lazy_)
    {
        return;
    }
    dial(*next, now);
}
