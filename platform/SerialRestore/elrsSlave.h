#pragma once

#include "generated/target.h"

#if CB_ELRS_RESTORE

#include <Arduino.h>

// The esptool slave a standard ExpressLRS flashing tool talks to once the
// restore trigger is accepted and the hardware name announced.
//
// Everything behind this header is ExpressLRS source, vendored from
// src/lib/SerialUpdate at 4.1.0 and not rewritten; UPSTREAM.md beside it lists
// the files, digests and every differing line. A re-derived wire protocol is
// not the wire protocol, and the value is that an unmodified tool talks to it.
//
// Two calls: upstream's own integration seam. The device shape around them is
// ours: src/appElrsRestore.cpp.

// Bind the UART the slave answers on and allocate its receive buffer. Called
// once, after the announcement; entering the slave is terminal (ESP.restart()
// or a power cycle ends it).
void elrsSlaveBegin(HardwareSerial &port);

// One received byte, SLIP-framed; a completed frame executes in-line.
void elrsSlaveFeed(uint8_t b);

#endif
