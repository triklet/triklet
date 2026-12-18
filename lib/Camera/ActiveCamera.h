#pragma once

#include <stdint.h>

#include "Backoff.h"
#include "CameraDriver.h"
#include "CameraDrivers.h"
#include "CameraLazy.h"
#include "CameraSet.h"

class ActiveCamera
{
public:
    struct Config
    {
        uint32_t backoffBaseMs;
        uint32_t backoffCeilingMs;
        uint32_t bootListenMs;
        uint32_t wakeHoldMs;

        Config()
            : backoffBaseMs(1000), backoffCeilingMs(5000), bootListenMs(10000), wakeHoldMs(10000) {}
    };

    using LazyState = CameraLazy;

    ActiveCamera(CameraSet &set, CameraDrivers &drivers, const Config &cfg = Config());

    void begin();

    void setLazy(bool on) { lazy_ = on; }
    bool lazy() const { return lazy_; }

    LazyState lazyState() const;

    void setQuiet(bool quiet, uint32_t now);

    bool wakeForRecord(uint32_t now);
    bool wakeForTrigger(uint32_t now);
    bool pendingRecord() const { return carried_ != Carried::None; }
    bool pendingTrigger() const { return carried_ == Carried::Trigger; }
    void dropPendingRecord() { carried_ = Carried::None; }

    void update(uint32_t now);

    void adopt(uint8_t slot);

    void clearActive();

    void switchCamera(uint32_t now);

    uint8_t activeSlot() const { return activeSlot_; }
    bool listening() const { return started_ && !listened_; }

    bool wantsActiveReadiness() const;

    CameraDriver *driver() const { return driver_; }

    CameraLinkState linkState() const
    {
        return driver_ == nullptr ? CameraLinkState::Idle : driver_->linkState();
    }
    bool connected() const { return linkState() == CameraLinkState::Connected; }

private:
    bool listenOver(uint32_t now);
    void stepRound(uint32_t now);
    bool awaitingWakes(uint8_t rank, uint32_t now) const;
    bool wakeFirst(const CameraRecord &r, uint32_t now) const;
    bool notHeard(const SeenTable::Reading &seen, uint32_t now) const
    {
        return CameraSet::unheard(seen) || (awaitHeard_ && olderThanLoss(seen.msSinceHeard, now));
    }
    bool olderThanLoss(uint32_t ageMs, uint32_t now) const
    {
        return ageMs >= now - lostAt_;
    }
    void dial(const CameraRecord &r, uint32_t now);
    bool broadcasting(uint32_t now) const
    {
        return broadcastLive_ && (int32_t)(now - broadcastEnds_) < 0;
    }
    void broadcastFrom(uint32_t now)
    {
        broadcastLive_ = true;
        broadcastEnds_ = now + kWakeBroadcastMs;
    }
    LazyState idleReading(const CameraRecord &r, uint32_t now) const;
    LazyState withheld(uint32_t now) const;
    enum class Carried : uint8_t
    {
        None,
        Edge,
        Trigger
    };
    bool carry(uint32_t now, Carried press);
    void resetLazy()
    {
        carried_ = Carried::None;
        awaitHeard_ = false;
        unanswered_ = false;
        wakeOwed_ = false;
        wakeSpent_ = true;
    }
    void linkGone(uint32_t now);
    CameraDriver *driverForSlot(uint8_t slot) const;

    CameraSet &set_;
    CameraDrivers &drivers_;
    CameraDriver *driver_;

    uint8_t activeSlot_;
    EscalatingBackoff backoff_;
    uint32_t bootListenMs_;
    uint32_t listenStartMs_;
    bool started_;
    bool listenBegun_;
    bool listened_;

    uint32_t wakeHoldMs_;
    uint32_t lastNow_;
    uint32_t pendingAt_;
    uint32_t lostAt_;
    bool lazy_;
    Carried carried_;
    bool awaitHeard_;
    bool quiet_;

    bool wakeOwed_;
    bool unanswered_;
    bool roundArmed_;
    uint8_t roundNext_;
    bool broadcastLive_;
    uint32_t broadcastEnds_;
    bool wakeSpent_;
};
