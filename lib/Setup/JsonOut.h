#pragma once

#include <stdint.h>

class JsonOut
{
public:
    static const uint8_t kMaxDepth = 8;

    JsonOut(char *buf, uint16_t cap);

    static JsonOut window(char *out, uint16_t cap, uint16_t from);

    static JsonOut measure();

    void beginObject();
    void endObject();
    void beginArray();
    void endArray();

    void key(const char *k);

    void str(const char *s);
    void integer(long v);
    void unsignedInteger(uint32_t v);
    void boolean(bool v);
    void null();

    void clock(uint32_t v, uint32_t since = 0);

    bool ok() const { return ok_; }
    bool past() const { return mode_ == Mode::Window && len_ >= (uint32_t)from_ + cap_; }
    uint16_t length() const { return len_; }

    uint32_t digest() const { return digest_; }

private:
    enum class Mode : uint8_t
    {
        String,
        Window,
        Measure
    };

    JsonOut(char *buf, uint16_t cap, uint16_t from, Mode mode);

    void open(char bracket);
    void close(char bracket);
    void separator();
    void put(char c);
    void raw(const char *s);
    void quoted(const char *s);
    void mix(uint8_t b);

    char *buf_;
    uint16_t cap_;
    uint16_t from_;
    Mode mode_;
    uint16_t len_;
    bool ok_;
    uint8_t depth_;
    bool first_[kMaxDepth];
    bool afterKey_;
    uint32_t digest_;
};
