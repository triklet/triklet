#pragma once

#include <Arduino.h>

#include "MspPort.h"

// The flight controller's UART and MspPort.h's functions over it, kept out of
// lib/Msp so that compiles natively.

void fcSerialOpen();

// A no-op at the rate it is already at.
void fcSerialSetRate(uint32_t baud);

// Auto-baud counters on; they only count, reception continues at the set rate.
void fcSerialStartWireCounters();

// The sender's bit rate from the shortest low pulse of the burst that just
// closed (WireBurst), counted at CB_UART_PULSE_CLOCK_HZ whatever the port's
// rate. 0 on every other pass and before the counters start.
uint32_t fcSerialTakeWireBaud();

// For the maintenance actions, the receiver restore and bench replies.
HardwareSerial &fcSerial();
