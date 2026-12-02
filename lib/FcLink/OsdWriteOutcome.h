#pragma once

#include <stdint.h>

// How one OSD text write ended. Delivered and Refused come from the FC and
// settle the slot; the other three leave its content unknown, so it is written
// again. They stay distinct so an undeliverable write is not mistaken for an FC
// that went away.
enum class OsdWriteOutcome : uint8_t
{
    Delivered,     // the FC answered
    Refused,       // the FC answered '!': understood and refused
    TimedOut,      // the port took the frame; no reply before the deadline
    Undeliverable, // the port would not take the frame; it never went out
    Aborted,       // abandoned because the FC association changed
};
