#pragma once

#include <stdint.h>

#include "CameraAdvert.h"
#include "CameraDriver.h"

class CameraDrivers : public CameraServing
{
public:
    static const uint8_t kMax = 3;

    CameraDrivers()
        : count_(0), drivers_() {}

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
