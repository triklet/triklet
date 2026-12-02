#pragma once

#include <stdint.h>

// Every key in NVS namespace `cb`; two per document for the A/B pair.
static const uint8_t kPairKeyA = 0;
static const uint8_t kPairKeyB = 1;
static const uint8_t kConfigKeyA = 2;
static const uint8_t kConfigKeyB = 3;

static const uint8_t kIdentityKey = 4;

static const uint8_t kDetailsKey = 5;

// Records static_assert their size against this.
static const uint16_t kBlobCapBytes = 512;
