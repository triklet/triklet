#pragma once

#include <stdint.h>

#include "SetupSnapshot.h"

// The snapshot on GET /api/status and every SSE frame. A maximal snapshot
// fits (test_setup holds it); buffers are allocated only in SETUP.
static const uint16_t kSnapshotJsonBytes = 7936;

// The sections a product may leave out of its document. A product without the
// FC link, Identify or the update path leaves their keys out entirely; every
// other key is always written.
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

// 0 when it did not fit. `digest` ignores uptime and ages.
uint16_t writeSnapshotJson(const SetupSnapshot &s, char *buf, uint16_t cap, uint32_t *digest = nullptr,
                           uint16_t sections = SnapshotSection::All);

// The snapshot's `update` object alone, the reply to the upload routes.
static const uint16_t kUpdateJsonBytes = 192;
uint16_t writeUpdateJson(const UpdateStatus &u, char *buf, uint16_t cap);
