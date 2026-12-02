#pragma once

#include <stdint.h>

#include "SnapshotCodec.h"

// Least significant octet first.
inline void lePut(uint8_t *at, uint32_t v, uint8_t octets)
{
    for (uint8_t i = 0; i < octets; i++)
    {
        at[i] = (uint8_t)(v >> (8 * i));
    }
}

inline uint32_t leGet(const uint8_t *at, uint8_t octets)
{
    uint32_t v = 0;
    for (uint8_t i = 0; i < octets; i++)
    {
        v |= (uint32_t)at[i] << (8 * i);
    }
    return v;
}

// The one-copy record frame (identity, connection details):
//
//   [ magic u32 ][ schema u16 ][ body ][ crc32 u32 ]
//
// The CRC covers everything before it.
static const uint16_t kRecordHeadBytes = 6;
static const uint16_t kRecordCrcBytes = 4;

// Seals a body already in place; `bytes` is the whole record.
inline void recordSeal(uint8_t *buf, uint16_t bytes, uint32_t magic, uint16_t schema)
{
    const uint16_t crcAt = (uint16_t)(bytes - kRecordCrcBytes);
    lePut(buf, magic, 4);
    lePut(buf + 4, schema, 2);
    lePut(buf + crcAt, snapshotCrc32(buf, crcAt), 4);
}

inline bool recordIntact(const uint8_t *buf, uint16_t len, uint16_t bytes, uint32_t magic, uint16_t schema)
{
    const uint16_t crcAt = (uint16_t)(bytes - kRecordCrcBytes);
    return len == bytes && leGet(buf, 4) == magic && leGet(buf + 4, 2) == schema &&
           leGet(buf + crcAt, 4) == snapshotCrc32(buf, crcAt);
}
