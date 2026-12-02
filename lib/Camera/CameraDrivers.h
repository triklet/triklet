#pragma once

#include <stdint.h>

#include "CameraAdvert.h"
#include "CameraDriver.h"

// The drivers in this image; the record's model chooses the driver, for
// selection, connection and binding alike. A record no driver serves stays
// paired and displayed but is never selected. Allocation-free; assembled once
// before the stack starts and never changed.
class CameraDrivers : public CameraServing
{
public:
    // One per shipped family; BleCentral::kSessions follows it.
    static const uint8_t kMax = 3;

    CameraDrivers()
        : count_(0), drivers_() {}

    // False when full or the protocol is taken: two on one protocol would
    // depend on order.
    bool add(CameraDriver &driver)
    {
        if (count_ >= kMax || speaks(driver.protocol()))
        {
            return false;
        }
        drivers_[count_++] = &driver;
        return true;
    }

    uint8_t count() const { return count_; }
    CameraDriver *at(uint8_t i) const { return i < count_ ? drivers_[i] : nullptr; }

    // Asks canServe rather than comparing models, so a driver's own refusals
    // count.
    CameraDriver *forRecord(const CameraRecord &record) const
    {
        for (uint8_t i = 0; i < count_; i++)
        {
            if (drivers_[i]->canServe(record))
            {
                return drivers_[i];
            }
        }
        return nullptr;
    }

    bool canServe(const CameraRecord &record) const override
    {
        return forRecord(record) != nullptr;
    }

    // The first driver whose rule matches, in registration order.
    AdvertIdentity advertIdentity(const AdvertFacts &f) const
    {
        for (uint8_t i = 0; i < count_; i++)
        {
            const AdvertIdentity id = drivers_[i]->advertIdentity(f);
            if (id.recognised())
            {
                return id;
            }
        }
        return AdvertIdentity();
    }

    // The first family's awake bit (the GoPro's status byte, the Nano's
    // trailing state byte).
    CameraReadiness advertReadiness(const AdvertFacts &f) const
    {
        for (uint8_t i = 0; i < count_; i++)
        {
            const CameraReadiness r = drivers_[i]->advertReadiness(f);
            if (r != CameraReadiness::Unknown)
            {
                return r;
            }
        }
        return CameraReadiness::Unknown;
    }

    bool holds(const CameraRecord &record) const
    {
        for (uint8_t i = 0; i < count_; i++)
        {
            if (drivers_[i]->holds(record))
            {
                return true;
            }
        }
        return false;
    }

    // Every pass, every driver: an inactive one may still have a disconnect to
    // finish. Called by ActiveCamera only, to keep the pass order in one place.
    void updateAll(uint32_t now)
    {
        for (uint8_t i = 0; i < count_; i++)
        {
            drivers_[i]->update(now);
        }
    }

private:
    bool speaks(CameraProtocol protocol) const
    {
        for (uint8_t i = 0; i < count_; i++)
        {
            if (drivers_[i]->protocol() == protocol)
            {
                return true;
            }
        }
        return false;
    }

    uint8_t count_;
    CameraDriver *drivers_[kMax];
};
