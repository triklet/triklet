#pragma once

#if defined(CB_CAMERA)

#include <stdint.h>

void bleGattBegin();

bool bleGattWrite(uint16_t conn, uint16_t handle, const uint8_t *data, uint16_t len);

uint8_t bleGattReadByUuid16(uint16_t conn, uint16_t uuid, uint8_t *out, uint8_t cap);

#endif
