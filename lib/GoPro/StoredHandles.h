#pragma once

#include <stdint.h>

#include "CameraSlots.h"

class StoredHandles
{
public:
    enum class Opened : uint8_t
    {
        Discovered,
        Stored,
        Replaced
    };

    static const uint32_t kAnswerMs = 2000;

    static uint8_t slotBit(uint8_t slot)
    {
        static_assert(kCameraSlots <= 8, "the mask is one octet");
        return (slot >= 1 && slot <= kCameraSlots) ? (uint8_t)(1u << (slot - 1)) : 0;
    }

    bool offers(uint8_t slot) const { return (untrusted_ & slotBit(slot)) == 0; }

    void forget(uint8_t slot) { untrusted_ = (uint8_t)(untrusted_ & ~slotBit(slot)); }

    void dialling(uint8_t slot) { slot_ = slot; }

    void opened(Opened how)
    {
        if (how == Opened::Replaced)
        {
            distrust(slotBit(slot_));
        }
    }

    void up(uint32_t now, Opened how)
    {
        opened(how);
        link_ = how == Opened::Stored ? slotBit(slot_) : 0;
        heard_ = false;
        refused_ = false;
        upAt_ = now;
    }

    void heard() { heard_ = true; }
    void refused() { refused_ = true; }

    bool rediscoverDue(uint32_t now)
    {
        if (link_ == 0 || heard_ || (!refused_ && (int32_t)(now - upAt_) < (int32_t)kAnswerMs))
        {
            return false;
        }
        distrust(link_);
        link_ = 0;
        return true;
    }

    void handshakeFailed() { distrust(link_); }

private:
    void distrust(uint8_t b) { untrusted_ = (uint8_t)(untrusted_ | b); }

    uint8_t untrusted_ = 0;
    uint8_t slot_ = 0;
    uint8_t link_ = 0;
    bool heard_ = false;
    bool refused_ = false;
    uint32_t upAt_ = 0;
};
