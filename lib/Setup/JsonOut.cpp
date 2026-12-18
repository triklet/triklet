#include "JsonOut.h"

#include <stdio.h>

JsonOut::JsonOut(char *buf, uint16_t cap, uint16_t from, Mode mode)
    : buf_(buf), cap_(cap), from_(from), mode_(mode), len_(0), ok_(true), depth_(0), first_(),
      afterKey_(false), digest_(2166136261u)
{
}

JsonOut::JsonOut(char *buf, uint16_t cap)
    : JsonOut(buf, buf != nullptr && cap > 0 ? (uint16_t)(cap - 1) : 0, 0, Mode::String)
{
    ok_ = buf != nullptr && cap > 0;
    if (ok_)
    {
        buf_[0] = 0;
    }
}

JsonOut JsonOut::window(char *out, uint16_t cap, uint16_t from)
{
    return JsonOut(out, out != nullptr ? cap : 0, from, Mode::Window);
}

JsonOut JsonOut::measure()
{
    return JsonOut(nullptr, 0, 0, Mode::Measure);
}

void JsonOut::put(char c)
{
    if (!ok_ || past())
    {
        return;
    }
    const bool inside = len_ >= from_ && (uint16_t)(len_ - from_) < cap_;
    if ((mode_ == Mode::String && !inside) || len_ == UINT16_MAX)
    {
        ok_ = false;
        return;
    }
    if (inside)
    {
        buf_[len_ - from_] = c;
        if (mode_ == Mode::String)
        {
            buf_[len_ + 1] = 0;
        }
    }
    len_++;
    if (mode_ != Mode::Window)
    {
        mix((uint8_t)c);
    }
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
    if (past())
    {
        return;
    }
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
    if (past())
    {
        return;
    }
    separator();
    char n[16];
    snprintf(n, sizeof n, "%ld", v);
    raw(n);
}

void JsonOut::unsignedInteger(uint32_t v)
{
    if (past())
    {
        return;
    }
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
