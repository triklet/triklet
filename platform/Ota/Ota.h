#pragma once

#include "Updater.h"

// Update's updater over the framework's.

#if defined(CB_MAINT_BENCH)
#include <stdint.h>

// Marks a PENDING_VERIFY slot valid so bootloader rollback keeps the bench
// image across a power cycle. Returns a line naming the slot, its state and
// what was done.
const char *benchOtaClaimSlot();

enum class OtaBootOther : uint8_t
{
    Ok,
    NoOtherSlot, // no second OTA slot
    BadImage,    // the other slot holds no valid app
};

// Boots the receiver firmware still held in the other OTA slot.
OtaBootOther benchOtaBootOther();
#endif
