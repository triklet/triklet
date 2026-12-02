#pragma once

#include <stdint.h>

struct AdvertFacts;
struct AdvertIdentity;

// What every DJI camera shares. Manufacturer data: the company id, then the
// model byte (the camera's row in cameraModelAdvertised), then each protocol's
// own layout.

// Little-endian as NimBLE presents it. Byte 4 varies, so it is not matched.
static const uint8_t kDjiCompanyIdLo = 0xAA;
static const uint8_t kDjiCompanyIdHi = 0x08;

static const uint16_t kDjiServiceUuid16 = 0xFFF0;
static const uint16_t kDjiNotifyUuid16 = 0xFFF4; // notifications, both protocols
static const uint16_t kDjiWriteUuid16 = 0xFFF5;  // write-without-response, both protocols

// True when a manufacturer-data field is DJI's, and if so reads its model byte.
// `md` includes the two company-id bytes, so the model byte is md[2].
bool djiAdvertisedModel(const uint8_t *md, uint8_t len, uint8_t &model);

// A row that speaks a protocol needs the service too; one that speaks none is
// named by its model byte alone.
AdvertIdentity djiAdvertIdentity(const AdvertFacts &f);

// A DUML frame's start byte and its 10-bit declared length.
static const uint8_t kDjiDumlMagic = 0x55;
bool djiDumlFrameLength(const uint8_t *data, uint16_t len, uint16_t &total);
