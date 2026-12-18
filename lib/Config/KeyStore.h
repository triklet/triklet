#pragma once

#include <stdint.h>

bool keyStoreHolds(const uint8_t *bond, uint8_t len);

uint8_t keyStoreCount();

bool keyStoreAt(uint8_t index, uint8_t *bond, uint8_t &len);

bool keyStoreRemove(const uint8_t *bond, uint8_t len);
