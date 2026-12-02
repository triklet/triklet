#pragma once

#include <stdint.h>

#include "CameraSlots.h"

// Which slots the loop still offers stored handles this power-up, and whether a
// link opened on them has answered. The camera task reports how it opened; the
// loop judges.
class StoredHandles
{
public:
    enum class Opened : uint8_t
    {
        Discovered, // 0: what a link that says nothing opened by
        Stored,     // by the offered handles
        Replaced    // the offered handles failed at the open, and a discovery took over
    };

    // A healthy camera answers well inside this.
    static const uint32_t kAnswerMs = 2000;

    static uint8_t slotBit(uint8_t slot)
    {
        static_assert(kCameraSlots <= 8, "the mask is one octet");
        return (slot >= 1 && slot <= kCameraSlots) ? (uint8_t)(1u << (slot - 1)) : 0;
    }

    bool offers(uint8_t slot) const { return (untrusted_ & slotBit(slot)) == 0; }

    void forget(uint8_t slot) { untrusted_ = (uint8_t)(untrusted_ & ~slotBit(slot)); }

    void dialling(uint8_t slot) { slot_ = slot; }

    // The connect in hand opened, or failed to, this way: Replaced marks its
    // slot, at the Up or at the failure.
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

    // True once, when a stored-handle link went unheard or refused a write:
    // rediscover it, and never offer its slot again.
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
    uint8_t slot_ = 0; // of the connect in hand
    uint8_t link_ = 0; // its slot bit, while it runs on stored handles
    bool heard_ = false;
    bool refused_ = false;
    uint32_t upAt_ = 0;
};
