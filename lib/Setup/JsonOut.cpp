#include "JsonOut.h"

#include <stdio.h>

JsonOut::JsonOut(char *buf, uint16_t cap)
    : buf_(buf), cap_(cap), len_(0), ok_(buf != nullptr && cap > 0), depth_(0), first_(),
      afterKey_(false), digest_(2166136261u)
{
    if (ok_)
    {
        buf_[0] = 0;
    }
}

void JsonOut::put(char c)
{
    if (!ok_)
    {
        return;
    }
    // One byte is always kept for the terminator, so the buffer reads as a
    // string however far the document got.
    if (len_ + 1 >= cap_)
    {
        ok_ = false;
        return;
    }
    buf_[len_++] = c;
    buf_[len_] = 0;
    mix((uint8_t)c);
}

void JsonOut::mix(uint8_t b)
{
    digest_ = (digest_ ^ b) * 16777619u;
}

void JsonOut::raw(const char *s)
{
    for (; *s; s++)
    {
        put(*s);
    }
}

void JsonOut::quoted(const char *s)
{
    put('"');
    for (; *s; s++)
    {
        const unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\')
        {
            put('\\');
            put((char)c);
        }
        else if (c < 0x20)
        {
            char esc[8];
            snprintf(esc, sizeof esc, "\\u%04x", (unsigned)c);
            raw(esc);
        }
        else
        {
            put((char)c);
        }
    }
    put('"');
}

// Before a value or a key: the comma an enclosing container needs after its
// first member. A value that follows a key needs none.
void JsonOut::separator()
{
    if (afterKey_)
    {
        afterKey_ = false;
        return;
    }
    if (depth_ == 0)
    {
        return;
    }
    if (first_[depth_ - 1])
    {
        first_[depth_ - 1] = false;
    }
    else
    {
        put(',');
    }
}

void JsonOut::open(char bracket)
{
    separator();
    if (depth_ >= kMaxDepth)
    {
        ok_ = false;
        return;
    }
    put(bracket);
    first_[depth_++] = true;
}

void JsonOut::close(char bracket)
{
    if (depth_ == 0)
    {
        ok_ = false;
        return;
    }
    depth_--;
    put(bracket);
}

void JsonOut::beginObject()
{
    open('{');
}
void JsonOut::endObject()
{
    close('}');
}
void JsonOut::beginArray()
{
    open('[');
}
void JsonOut::endArray()
{
    close(']');
}

void JsonOut::key(const char *k)
{
    separator();
    quoted(k);
    put(':');
    afterKey_ = true;
}

void JsonOut::str(const char *s)
{
    separator();
    quoted(s);
}

void JsonOut::integer(long v)
{
    separator();
    char n[16];
    snprintf(n, sizeof n, "%ld", v);
    raw(n);
}

void JsonOut::unsignedInteger(uint32_t v)
{
    separator();
    char n[16];
    snprintf(n, sizeof n, "%lu", (unsigned long)v);
    raw(n);
}

void JsonOut::clock(uint32_t v, uint32_t since)
{
    const uint32_t d = digest_;
    unsignedInteger(v);
    digest_ = d;
    for (uint8_t i = 0; i < 4; i++)
    {
        mix((uint8_t)(since >> (8 * i)));
    }
}

void JsonOut::boolean(bool v)
{
    separator();
    raw(v ? "true" : "false");
}

void JsonOut::null()
{
    separator();
    raw("null");
}
