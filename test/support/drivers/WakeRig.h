#pragma once

// The rig a model's wake and the active-camera selection are tested on: an
// ActiveCamera over a CameraSet and two families' drivers, one that wakes by
// its connection and reports readiness in its advertisement, one that wakes by
// broadcast and reports none, on an injected clock.
#include <string.h>

#include <unity.h>

#include "ActiveCamera.h"
#include "CameraAdvert.h"
#include "CameraBond.h"
#include "CameraProfile.h"
#include "CameraScan.h"
#include "CameraSet.h"

// What each slot's advertisement says, for the GoPro family: the one family
// here whose advertisement carries readiness. Unknown until a case sets it.
static CameraReadiness gReady[kCameraSlots + 1];

inline void resetReadiness()
{
    for (uint8_t s = 0; s <= kCameraSlots; s++)
        gReady[s] = CameraReadiness::Unknown;
}

inline uint8_t slotOfAddress(const BleBond &b)
{
    return (uint8_t)(b.addr[0] - 0x10);
}

inline uint8_t bit(uint8_t slot)
{
    return (uint8_t)(1u << (slot - 1));
}

// One family's driver. The camera answers a dial when it is present; a wake
// is counted and, for the broadcast family, accepted.
struct FakeDriver : public CameraDriver
{
    explicit FakeDriver(CameraProtocol p)
        : proto(p) {}

    CameraProtocol proto;
    CameraLinkState ls = CameraLinkState::Idle;
    uint8_t attempt = 0;
    bool present[kCameraSlots + 1] = {};
    bool pending = false;
    CameraLinkEvent event = CameraLinkEvent::Failed;

    uint32_t connects = 0;
    uint32_t connectAt = 0;
    bool lastWakeFirst = false;
    uint32_t wokenFirst = 0; // connects that carried the wake
    uint8_t woken[16] = {};  // the round's wakes, by slot, in order
    uint32_t wokenAt[16] = {};
    uint8_t wakes = 0;

    CameraProtocol protocol() const override { return proto; }
    CameraReadiness advertReadiness(const AdvertFacts &f) const override
    {
        const uint8_t s = slotOfAddress(f.bond);
        return proto == CameraProtocol::OpenGoPro && s >= 1 && s <= kCameraSlots ? gReady[s] : CameraReadiness::Unknown;
    }
    void connect(const CameraRecord &r, uint32_t now, bool wakeFirst) override
    {
        connectAt = now;
        attempt = r.slot;
        ls = CameraLinkState::Connecting;
        connects++;
        lastWakeFirst = wakeFirst;
        wokenFirst += wakeFirst ? 1 : 0;
    }
    bool wake(const CameraRecord &r, uint32_t now) override
    {
        woken[wakes] = r.slot;
        wokenAt[wakes] = now;
        wakes++;
        return proto == CameraProtocol::Rsdk;
    }
    void disconnect() override { ls = CameraLinkState::Idle; }
    CameraLinkState linkState() const override { return ls; }
    bool takeLinkEvent(CameraLinkEvent &out) override
    {
        if (!pending)
            return false;
        out = event;
        pending = false;
        return true;
    }
    void update(uint32_t) override
    {
        if (ls == CameraLinkState::Connecting)
        {
            const bool ok = present[attempt];
            ls = ok ? CameraLinkState::Connected : CameraLinkState::Idle;
            pending = true;
            event = ok ? CameraLinkEvent::Connected : CameraLinkEvent::Failed;
        }
    }
    void loseConnection()
    {
        ls = CameraLinkState::Idle;
        pending = true;
        event = CameraLinkEvent::Lost;
    }
    bool takeTelemetry(CameraTelemetry &) override { return false; }
    bool sendRecord(RecordDecision, uint32_t) override { return false; }
    bool sendMode(CameraMode, uint32_t) override { return false; }
    bool commandPending() const override { return false; }
    bool takeCommandOutcome(CameraCommand &, CameraCommandOutcome &) override { return false; }
    bool holds(const CameraRecord &r) const override
    {
        return ls == CameraLinkState::Connected && attempt == r.slot;
    }
};

const uint32_t kWindow = 30000;
const uint32_t kBoot = 10000;
const uint32_t kWakeAnswer = 10000; // the wake answer time
const CameraModel kGoPro = CameraModel::GoPro;
const CameraModel kAction6 = CameraModel::OsmoAction6;
using LS = ActiveCamera::LazyState;

struct Rig
{
    FakeDriver gopro;
    FakeDriver rsdk;
    CameraDrivers drivers;
    CameraScan scan;
    CameraSet set;
    ActiveCamera ac;
    uint32_t now;
    uint32_t began;

    explicit Rig(bool lazy = false)
        : gopro(CameraProtocol::OpenGoPro), rsdk(CameraProtocol::Rsdk), scan(drivers), set(scan, kWindow),
          ac(set, drivers), now(1000), began(0)
    {
        drivers.add(gopro);
        drivers.add(rsdk);
        ac.setLazy(lazy);
    }

    FakeDriver &driverOf(uint8_t slot) { return set.bySlot(slot)->model == kAction6 ? rsdk : gopro; }

    // A camera paired in the next slot, so the next priority, present to a dial.
    uint8_t pair(CameraModel model)
    {
        CameraRecord r;
        r.slot = set.freeSlot();
        r.model = model;
        BleBond b;
        b.addr[0] = (uint8_t)(0x10 + r.slot);
        for (uint8_t i = 1; i < 6; i++)
            b.addr[i] = (uint8_t)(i + 1);
        b.type = 0;
        r.bondLen = b.pack(r.bond);
        strcpy(r.cameraName, "Cam");
        strcpy(r.osdName, "CAM");
        const uint8_t slot = set.restore(r);
        driverOf(slot).present[slot] = true;
        return slot;
    }

    void hear(uint8_t slot)
    {
        BleAdvert a = {};
        TEST_ASSERT_TRUE(BleBond::unpack(*set.bySlot(slot), a.bond));
        a.ms = now;
        scan.hear(a);
    }
    void hearAll(uint8_t heardMask)
    {
        for (uint8_t s = 1; s <= kCameraSlots; s++)
        {
            if ((heardMask & bit(s)) != 0)
                hear(s);
        }
    }

    void pass(uint32_t ms = 10)
    {
        now += ms;
        ac.update(now);
    }

    void runFor(uint32_t ms)
    {
        for (uint32_t t = 0; t < ms; t += 100)
            pass(100);
    }

    // Entering RUN: the window opens and the listening begins.
    void start()
    {
        ac.begin();
        pass();
        began = now;
    }

    // Passes until the listening ends, hearing `heard` every 500 ms as an
    // advertiser would; the time it took.
    uint32_t listen(uint8_t heardMask)
    {
        uint32_t next = now;
        while (ac.listening())
        {
            if ((int32_t)(now - next) >= 0)
            {
                hearAll(heardMask);
                next = now + 500;
            }
            pass(50);
        }
        return now - began;
    }

    // Power-up with `heard` heard once: the listening runs to its bound
    // where some camera is never heard.
    void boot(uint8_t heardMask)
    {
        start();
        hearAll(heardMask);
        while (ac.listening())
            pass(100);
        pass();
    }

    // A camera the round woke answers: it advertises, a second after the
    // broadcast.
    void answers(uint8_t slot)
    {
        pass(1000);
        hear(slot);
        pass();
    }
};
