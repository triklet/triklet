#pragma once

#include <stdint.h>

enum class BlobRead : uint8_t
{
    Ok,
    Absent,
    Failed,
};

BlobRead blobRead(uint8_t key, uint8_t *buf, uint16_t &len);

bool blobWrite(uint8_t key, const uint8_t *buf, uint16_t len);

bool blobErase(uint8_t key);
