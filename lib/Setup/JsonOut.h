#pragma once

#include <stdint.h>

// A JSON emitter into a caller's buffer: no allocation, no parser, RFC 8259
// string escaping only. A document that does not fit leaves ok() false; the
// caller sends nothing rather than a truncated document.
class JsonOut
{
public:
    static const uint8_t kMaxDepth = 8;

    JsonOut(char *buf, uint16_t cap);

    void beginObject();
    void endObject();
    void beginArray();
    void endArray();

    // Inside an object: the key of the next value.
    void key(const char *k);

    void str(const char *s);
    void integer(long v);
    // For times and counts: integer() would print them negative past 2^31.
    void unsignedInteger(uint32_t v);
    void boolean(bool v);
    void null();

    // A value that moves with time alone, left out of digest(); `since` goes
    // in instead, so a new event of the same kind still changes it.
    void clock(uint32_t v, uint32_t since = 0);

    bool ok() const { return ok_; }
    uint16_t length() const { return len_; }

    // FNV-1a over every byte written except clock() values.
    uint32_t digest() const { return digest_; }

private:
    void open(char bracket);
    void close(char bracket);
    void separator();
    void put(char c);
    void raw(const char *s);
    void quoted(const char *s);
    void mix(uint8_t b);

    char *buf_;
    uint16_t cap_;
    uint16_t len_;
    bool ok_;
    uint8_t depth_;
    bool first_[kMaxDepth];
    bool afterKey_;
    uint32_t digest_;
};
