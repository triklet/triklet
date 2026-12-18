#pragma once

#include <stdint.h>

#include "CameraBond.h"
#include "CameraDriver.h"
#include "CameraSlots.h"

class CameraScan;

static const uint32_t kLazyUnheardMs = 15000;

enum class CameraPresence : uint8_t
{
    NotDetected,
    Detected,
    DetectedAwake,
    DetectedAsleep,
    Connected,
    DetectedOffline,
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

    void observe(uint32_t now);

    bool windowOpen(uint32_t now) const;
    uint32_t windowLeftMs(uint32_t now) const;

    bool wakeCandidate(const CameraRecord &record, const CameraServing *serviceableBy) const;
    void markWoken(const CameraRecord &record, uint32_t now);
    bool wokenByBridge(const CameraRecord &record) const;
    bool wokenWithin(const CameraRecord &record, uint32_t withinMs, uint32_t now) const;

    bool detected(const CameraRecord &record) const;

    uint8_t add(CameraModel model, const uint8_t *bond, uint8_t bondLen,
                const char *cameraName, const char *osdName);

    uint8_t restore(const CameraRecord &record);

    bool removeSlot(uint8_t slot);

    uint8_t freeSlot() const;

    uint8_t count() const { return priorityCount_; }
    bool full() const { return priorityCount_ >= kCameraSlots; }

    const CameraRecord *byPriority(uint8_t index) const;
    const CameraRecord *bySlot(uint8_t slot) const;

    int8_t priorityIndexOfSlot(uint8_t slot) const;

    const CameraRecord *slots() const { return records_; }

    bool rename(uint8_t slot, const char *cameraName, const char *osdName);
    bool setOrder(const uint8_t *slotsByPriority, uint8_t count);

    void raisePriority(uint8_t index);
    void lowerPriority(uint8_t index);

    void setUnusable(uint8_t slotMask) { unusable_ = slotMask; }
    bool usable(const CameraRecord &record) const;

    CameraPresence presence(const CameraRecord &record) const;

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

    bool choiceSettledWithin(uint32_t withinMs, uint32_t now, const CameraServing *serviceableBy) const;

    const CameraRecord *nextDetectedAfter(uint8_t afterSlot,
                                          const CameraServing *serviceableBy = nullptr) const;

    bool needsActiveReadiness(const CameraServing *serviceableBy = nullptr) const;

    SeenTable::Reading seenReading(const CameraRecord &record, uint32_t now) const;
    static bool unheard(const SeenTable::Reading &r) { return r.msSinceHeard >= kLazyUnheardMs; }

private:
    void publishAddresses();

    bool selectable(const CameraRecord &record, const CameraServing *serviceableBy) const;

    bool rankedAwake(const CameraRecord &record) const;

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
    uint8_t detected_;
    uint8_t woken_;
    uint32_t wokenAtMs_[kCameraSlots];

    CameraRecord records_[kCameraSlots];
    uint8_t priority_[kCameraSlots];
    uint8_t priorityCount_;
    uint8_t unusable_;
};
