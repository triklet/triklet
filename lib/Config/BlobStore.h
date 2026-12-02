#pragma once

#include <stdint.h>

// Storage seam under SnapshotStore; Store implements it over NVS.
//
// Absent only when the backend says the key holds nothing. Too large and
// backend errors are Failed, so a load never mistakes a failed read for Blank.
enum class BlobRead : uint8_t
{
    Ok,
    Absent,
    Failed,
};

// `len` is capacity in, blob length out (valid on Ok only).
BlobRead blobRead(uint8_t key, uint8_t *buf, uint16_t &len);

// May have written part of the blob on false; commits read back and compare.
bool blobWrite(uint8_t key, const uint8_t *buf, uint16_t len);

// Afterwards the key reads Absent. True if it already held nothing.
bool blobErase(uint8_t key);
