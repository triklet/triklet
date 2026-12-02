#pragma once

#include <stdint.h>

// Copies at most `cap` bytes and always terminates, so dst must hold cap + 1. A
// null src copies nothing.
inline void copyBounded(char *dst, const char *src, uint8_t cap)
{
    uint8_t i = 0;
    if (src != nullptr)
    {
        for (; i < cap && src[i] != 0; i++)
            dst[i] = src[i];
    }
    dst[i] = 0;
}

// How many of `len` UTF-8 bytes fit in `cap` without splitting a character.
// Safe on an unterminated source: s[cap] is read only when len covers it.
inline uint8_t utf8Fit(const char *s, uint8_t len, uint8_t cap)
{
    if (len <= cap)
    {
        return len;
    }
    uint8_t n = cap;
    while (n > 0 && ((uint8_t)s[n] & 0xC0) == 0x80)
    {
        n--;
    }
    return n;
}
