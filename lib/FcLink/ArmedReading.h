#pragma once

#include <stdint.h>

// One reading per Setup request, never a camera-control input. Betaflight: the
// ARM box located through MSP_BOXIDS; INAV: armingFlags bit 2 of
// MSP2_INAV_STATUS. No positive answer is Unknown, never a default Disarmed.

enum class ArmedReading : uint8_t
{
    Unknown,
    Disarmed,
    Armed,
};
