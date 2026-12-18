#pragma once

#include <stdint.h>

#include "SetupSnapshot.h"

static const uint16_t kSnapshotJsonBytes = 7936;

namespace SnapshotSection
{
static const uint16_t Fc = 1u << 0;
static const uint16_t Rc = 1u << 1;
static const uint16_t Entry = 1u << 2;
static const uint16_t Identify = 1u << 3;
static const uint16_t Monitor = 1u << 4;
static const uint16_t FcSupported = 1u << 5;
static const uint16_t Osd = 1u << 6;
static const uint16_t Network = 1u << 7;
static const uint16_t Update = 1u << 8;
static const uint16_t All = (1u << 9) - 1;
} // namespace SnapshotSection

uint16_t measureSnapshotJson(const SetupSnapshot &s, uint16_t sections, uint32_t &digest);

uint16_t snapshotJsonWindow(const SetupSnapshot &s, uint16_t sections, uint16_t from, char *out, uint16_t cap);

uint16_t writeSnapshotJson(const SetupSnapshot &s, char *buf, uint16_t cap, uint32_t *digest = nullptr,
                           uint16_t sections = SnapshotSection::All);

static const uint16_t kUpdateJsonBytes = 192;
uint16_t writeUpdateJson(const UpdateStatus &u, char *buf, uint16_t cap);
