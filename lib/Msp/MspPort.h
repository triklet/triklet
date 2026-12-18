#pragma once

#include <stdint.h>

static const uint32_t kFcBaud = 115200;

bool mspPortWrite(const uint8_t *data, uint8_t len);

uint8_t mspPortRead(uint8_t *dst, uint8_t max);
