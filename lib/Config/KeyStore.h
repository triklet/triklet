#pragma once

#include <stdint.h>

// The BLE bond store, as free functions Ble implements so Reconcile builds
// without the stack. A bond is the opaque bytes PairRecord::bond carries.

bool keyStoreHolds(const uint8_t *bond, uint8_t len);

// Enumeration order is the backend's and may change under a removal.
uint8_t keyStoreCount();

// `len` is capacity in, bond length out. False out of range or too large.
bool keyStoreAt(uint8_t index, uint8_t *bond, uint8_t &len);

bool keyStoreRemove(const uint8_t *bond, uint8_t len);
