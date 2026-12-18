#pragma once

#include <Arduino.h>

#include "MspPort.h"

void fcSerialOpen();

void fcSerialSetRate(uint32_t baud);

void fcSerialStartWireCounters();

uint32_t fcSerialTakeWireBaud();

HardwareSerial &fcSerial();
