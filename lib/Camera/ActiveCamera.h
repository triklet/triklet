#pragma once

#include <stdint.h>

#include "Backoff.h"
#include "CameraDriver.h"
#include "CameraDrivers.h"
#include "CameraLazy.h"
#include "CameraSet.h"

// Decides which one camera the bridge holds and drives its CameraDriver.
// Selection listens on entering RUN until the choice cannot change or the bound
// elapses; a lost link reconnects the same camera under backoff, and only
// Switch Camera or removal changes it. A camera woken by broadcast ranks as
// asleep. Nothing is connected until the selection is made; one heard later
// inside the detection window is selected by the same rule while none is. Once
// listening ends, the wake round broadcasts once per power-up, one at a time,
// to each paired camera that wakes by broadcast and was not heard. Pure policy
// over the driver interface with an injected clock; driver outcomes are events
// taken once, so a synchronously failing connect still backs off.

class ActiveCamera
{
public:
    struct Config
    {
        uint32_t backoffBaseMs;
        uint32_t backoffCeilingMs; // >= 5 s
        uint32_t bootListenMs;     // the listening bound, 10 s
        uint32_t wakeHoldMs;       // How long a carried Record press waits

        Config()
            : backoffBaseMs(1000), backoffCeilingMs(5000), bootListenMs(10000), wakeHoldMs(10000) {}
    };

    using LazyState = CameraLazy;

    ActiveCamera(CameraSet &set, CameraDrivers &drivers, const Config &cfg = Config());

    // Entering RUN. Nothing is selected; the first update begins the listening.
    void begin();

    // Lazy start: the active camera is dialled only when read awake. Set before
    // begin().
    void setLazy(bool on) { lazy_ = on; }
    bool lazy() const { return lazy_; }

    LazyState lazyState() const; // as of the last update()

    // While a firmware update holds the session the link is closed (not a
    // loss), nothing is dialled and no press is carried; afterwards the camera
    // reconnects.
    void setQuiet(bool quiet, uint32_t now);

    // True when the press is carried across the wake's connect (lazy start,
    // connect withheld); the connect then begins on the next update, outside
    // the backoff's spacing.
    bool wakeForRecord(uint32_t now);
    bool wakeForTrigger(uint32_t now);
    // CameraPump resolves the carried press; 10 s, a failed connect, Switch
    // Camera, Setup entry, removal and a Record Switch's leaving edge drop it.
    bool pendingRecord() const { return carried_ != Carried::None; }
    bool pendingTrigger() const { return carried_ == Carried::Trigger; }
    void dropPendingRecord() { carried_ = Carried::None; }

    void update(uint32_t now);

    // A committed or failed pairing hands over the camera it leaves connected.
    void adopt(uint8_t slot);

    // The active camera was removed: select again over what remains, without a
    // second listen.
    void clearActive();

    // Next detected camera in priority order, wrapping; a silent one is stepped
    // onto, not skipped. With no other detected it is a no-op and the link is
    // kept.
    void switchCamera(uint32_t now);

    uint8_t activeSlot() const { return activeSlot_; } // 0 while nothing is selected
    bool listening() const { return started_ && !listened_; }

    // True while listening with nothing selected and some eligible model
    // advertises its readiness only in a scan response.
    bool wantsActiveReadiness() const;

    // The one answer to "which driver", so the pass and the actions cannot
    // disagree.
    CameraDriver *driver() const { return driver_; }

    CameraLinkState linkState() const
    {
        return driver_ == nullptr ? CameraLinkState::Idle : driver_->linkState();
    }
    bool connected() const { return linkState() == CameraLinkState::Connected; }

private:
    bool listenOver(uint32_t now);
    // The next wake broadcast, when due and the window has room; before
    // selection only above the choice's rank.
    void stepRound(uint32_t now);
    // A camera above `rank` still to be woken, or woken and unheard within the
    // wake answer time.
    bool awaitingWakes(uint8_t rank, uint32_t now) const;
    bool wakeFirst(const CameraRecord &r, uint32_t now) const;
    // Unheard for 15 s, or not heard since its link went.
    bool notHeard(const SeenTable::Reading &seen, uint32_t now) const
    {
        return CameraSet::unheard(seen) || (awaitHeard_ && olderThanLoss(seen.msSinceHeard, now));
    }
    bool olderThanLoss(uint32_t ageMs, uint32_t now) const
    {
        return ageMs >= now - lostAt_;
    }
    // Waits while a broadcast is in the air: the radio sends one at a time.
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
    LazyState idleReading(const CameraRecord &r, uint32_t now) const; // None means connect
    LazyState withheld(uint32_t now) const;
    enum class Carried : uint8_t
    {
        None,
        Edge,
        Trigger
    };
    bool carry(uint32_t now, Carried press);
    // Lazy and wake state end with the camera they were about.
    void resetLazy()
    {
        carried_ = Carried::None;
        awaitHeard_ = false;
        unanswered_ = false;
        wakeOwed_ = false;
        wakeSpent_ = true;
    }
    // Lost or closed: not redialled blind, and not heard until a newer reading
    // arrives.
    void linkGone(uint32_t now);
    CameraDriver *driverForSlot(uint8_t slot) const;

    CameraSet &set_;
    CameraDrivers &drivers_;
    CameraDriver *driver_; // serves activeSlot_; null while none is selected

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
    uint32_t lostAt_; // link lost or dial failed; only newer readings count while awaitHeard_
    bool lazy_;
    Carried carried_;
    bool awaitHeard_;
    bool quiet_;

    bool wakeOwed_;   // the next dial carries the wake; consumed, so backoff retries only listen
    bool unanswered_; // a dial failed: under lazy start, offline until heard
    bool roundArmed_;
    uint8_t roundNext_;
    bool broadcastLive_;
    uint32_t broadcastEnds_;
    bool wakeSpent_; // the woken camera's standby is over; false only from begin() until then
};
