#pragma once

#include <stdint.h>

// Implemented over the FC UART, a host port, or the native suite's fake FC.
static const uint32_t kFcBaud = 115200;

// All or nothing: a partial write would desync the FC's parser.
bool mspPortWrite(const uint8_t *data, uint8_t len);

// Never blocks; returns the bytes taken.
uint8_t mspPortRead(uint8_t *dst, uint8_t max);
