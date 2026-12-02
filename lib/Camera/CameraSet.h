#pragma once

#include <stdint.h>

#include "CameraBond.h"
#include "CameraDriver.h"
#include "CameraSlots.h"

// Up to eight paired cameras in user priority order, and which are detected
// this power-up. Pure rules shared by RUN and SETUP; the connection is
// ActiveCamera's.

class CameraScan;

// A link-less camera unheard this long reads offline.
static const uint32_t kLazyUnheardMs = 15000;

// A camera's row on the Cameras tab. Unknown readiness reads Detected, never
// asleep.
enum class CameraPresence : uint8_t
{
    NotDetected,
    Detected,
    DetectedAwake,
    DetectedAsleep,
    Connected,
    DetectedOffline, // status scan only: unheard for 15 s
};

inline const char *cameraPresenceName(CameraPresence p)
{
    switch (p)
    {
    case CameraPresence::NotDetected:
        return "NotDetected";
    case CameraPresence::Detected:
        return "Detected";
    case CameraPresence::DetectedAwake:
        return "DetectedAwake";
    case CameraPresence::DetectedAsleep:
        return "DetectedAsleep";
    case CameraPresence::Connected:
        return "Connected";
    case CameraPresence::DetectedOffline:
        return "DetectedOffline";
    }
    return "?";
}

class CameraSet
{
public:
    CameraSet(CameraScan &scan, uint32_t windowMs);

    // The first call opens the detection window; while open, each record heard
    // or connected joins the detected set. Afterwards only add() and
    // removeSlot() change it.
    void observe(uint32_t now);

    bool windowOpen(uint32_t now) const; // also true before it opens
    uint32_t windowLeftMs(uint32_t now) const;

    // Paired, servable, woken by broadcast and not heard.
    bool wakeCandidate(const CameraRecord &record, const CameraServing *serviceableBy) const;
    // A camera the bridge woke ranks as asleep whatever it reports: the pilot
    // left it asleep.
    void markWoken(const CameraRecord &record, uint32_t now);
    bool wokenByBridge(const CameraRecord &record) const;
    bool wokenWithin(const CameraRecord &record, uint32_t withinMs, uint32_t now) const;

    // Heard inside this power-up's window, or paired this session; silence
    // never clears it.
    bool detected(const CameraRecord &record) const;

    // The lowest free slot (1..8) at the lowest priority; returns 0 when full
    // or on a bad argument. A camera just bound is detected.
    uint8_t add(CameraModel model, const uint8_t *bond, uint8_t bondLen,
                const char *cameraName, const char *osdName);

    // The boot's restore into the record's own slot (slots need not be
    // contiguous). 0 on failure.
    uint8_t restore(const CameraRecord &record);

    // Frees slot, names and bond and closes the gap in the order. True if the
    // slot was held.
    bool removeSlot(uint8_t slot);

    // The slot add() would give, or 0 when full; read to commit before the set
    // changes.
    uint8_t freeSlot() const;

    uint8_t count() const { return priorityCount_; }
    bool full() const { return priorityCount_ >= kCameraSlots; }

    const CameraRecord *byPriority(uint8_t index) const; // highest first, index < count()
    const CameraRecord *bySlot(uint8_t slot) const;      // null when free

    int8_t priorityIndexOfSlot(uint8_t slot) const; // 0 highest, -1 if not held

    // Free slots included; the scans' address filter.
    const CameraRecord *slots() const { return records_; }

    // setOrder takes every held slot exactly once, highest first, else changes
    // nothing. Neither moves an address, so the scan's filter is not
    // republished.
    bool rename(uint8_t slot, const char *cameraName, const char *osdName);
    bool setOrder(const uint8_t *slotsByPriority, uint8_t count);

    // No-op at the ends.
    void raisePriority(uint8_t index);
    void lowerPriority(uint8_t index);

    // Slots whose bond the key store no longer holds: never selected or
    // switched to. Slot 1 in bit 0; removeSlot() clears the bit.
    void setUnusable(uint8_t slotMask) { unusable_ = slotMask; }
    bool usable(const CameraRecord &record) const;

    CameraPresence presence(const CameraRecord &record) const;

    // The highest-priority detected camera ranked awake, else the
    // highest-priority detected one, among records `serviceableBy` can open.
    // rank is the priority index (count() with none).
    struct Choice
    {
        const CameraRecord *record;
        uint8_t rank;
        bool awake;
    };
    Choice choose(const CameraServing *serviceableBy) const;
    const CameraRecord *selectActive(const CameraServing *serviceableBy) const
    {
        return choose(serviceableBy).record;
    }

    // The choice cannot change: the best camera heard awake within `withinMs`
    // has every record above it heard, or every record is heard. Heard awake is
    // a reading of awake, or any hearing of a model that carries no readiness.
    // True for an empty set.
    bool choiceSettledWithin(uint32_t withinMs, uint32_t now, const CameraServing *serviceableBy) const;

    // Next detected after `afterSlot` in priority order, wrapping; a camera
    // gone silent is still stepped onto. 0 gives the highest. A null
    // `serviceableBy` keeps every detected record.
    const CameraRecord *nextDetectedAfter(uint8_t afterSlot,
                                          const CameraServing *serviceableBy = nullptr) const;

    // Any selectable record whose model's readiness a passive scan cannot see.
    // Detection is not asked: an unheard camera is what the listening is for.
    bool needsActiveReadiness(const CameraServing *serviceableBy = nullptr) const;

    SeenTable::Reading seenReading(const CameraRecord &record, uint32_t now) const;
    static bool unheard(const SeenTable::Reading &r) { return r.msSinceHeard >= kLazyUnheardMs; }

private:
    // On every membership change and nowhere else.
    void publishAddresses();

    bool selectable(const CameraRecord &record, const CameraServing *serviceableBy) const;

    // Detected, not reported asleep, not woken by the bridge.
    bool rankedAwake(const CameraRecord &record) const;

    // Closed is a latch, so a late pass never reopens it and the clock may
    // wrap.
    enum class Window : uint8_t
    {
        Unopened,
        Open,
        Closed
    };

    CameraScan &scan_;
    uint32_t windowMs_;
    uint32_t windowStartMs_;
    Window window_;
    uint8_t detected_;                 // one bit per slot, slot 1 in bit 0
    uint8_t woken_;                    // the cameras the bridge sent a wake
    uint32_t wokenAtMs_[kCameraSlots]; // and when, wokenAtMs_[slot-1]

    // Stored by slot for stable identity; priority_ holds slot numbers, highest
    // first.
    CameraRecord records_[kCameraSlots]; // records_[slot-1]
    uint8_t priority_[kCameraSlots];
    uint8_t priorityCount_;
    uint8_t unusable_;
};
