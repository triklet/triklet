#pragma once

#include "generated/target.h"

#if CB_ELRS_RESTORE

#include <Arduino.h>

void elrsSlaveBegin(HardwareSerial &port);

void elrsSlaveFeed(uint8_t b);

#endif
