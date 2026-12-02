#pragma once

// Blocking GATT requests by handle, on the worker task, for a client with no
// attribute table whose handles were kept from an earlier discovery.

#if defined(CB_CAMERA)

#include <stdint.h>

// Before the worker runs.
void bleGattBegin();

// False on refusal or link loss. Unbounded wait, as in NimBLE's own blocking
// calls: the host answers every request it accepted.
bool bleGattWrite(uint16_t conn, uint16_t handle, const uint8_t *data, uint16_t len);

// One Read By Type over the whole table. Returns the bytes copied (at most
// `cap`), 0 when the peer did not answer.
uint8_t bleGattReadByUuid16(uint16_t conn, uint16_t uuid, uint8_t *out, uint8_t cap);

#endif // CB_CAMERA
