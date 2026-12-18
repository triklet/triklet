#pragma once

#include <stdint.h>

struct AdvertFacts;
struct AdvertIdentity;

static const uint8_t kDjiCompanyIdLo = 0xAA;
static const uint8_t kDjiCompanyIdHi = 0x08;

static const uint16_t kDjiServiceUuid16 = 0xFFF0;
static const uint16_t kDjiNotifyUuid16 = 0xFFF4;
static const uint16_t kDjiWriteUuid16 = 0xFFF5;

bool djiAdvertisedModel(const uint8_t *md, uint8_t len, uint8_t &model);

AdvertIdentity djiAdvertIdentity(const AdvertFacts &f);

static const uint8_t kDjiDumlMagic = 0x55;
bool djiDumlFrameLength(const uint8_t *data, uint16_t len, uint16_t &total);
