#include "TargetScan.h"

#include <string.h>

namespace
{

static_assert(TargetScan::kPrefixBytes == sizeof(uint32_t), "the window is one prefix wide");

bool graphic(uint8_t b)
{
    return b > 0x20 && b < 0x7F;
}

} // namespace

TargetScan::TargetScan(const TargetPattern *patterns, uint8_t count)
    : patterns_(patterns), count_(count < kPatterns ? count : kPatterns)
{
    for (uint8_t i = 0; i < count_; i++)
    {
        key_[i] = 0;
        for (uint8_t k = 0; k < kPrefixBytes; k++)
        {
            key_[i] = key_[i] << 8 | (uint8_t)patterns_[i].prefix[k];
        }
    }
    reset();
}

void TargetScan::reset()
{
    window_ = 0;
    reading_ = false;
    readPattern_ = 0;
    found_ = false;
    pattern_ = 0;
}

void TargetScan::feed(const uint8_t *data, size_t len)
{
    // A Camera Bridge marker ends the scan; an ExpressLRS name does not.
    for (size_t i = 0; i < len && (!found_ || expressLrs()); i++)
    {
        byte(data[i]);
    }
}

bool TargetScan::matches() const
{
    return found_ && strcmp(name_, patterns_[pattern_].name) == 0;
}

void TargetScan::byte(uint8_t b)
{
    if (reading_)
    {
        if (b == 0 && readLen_ > 0)
        {
            reading_ = false;
            // A Camera Bridge marker replaces whatever is held. An ExpressLRS
            // name is held only while nothing is, so the first one stands.
            const bool bridge = !patterns_[readPattern_].expressLrs;
            if (bridge || !found_)
            {
                memcpy(name_, read_, readLen_);
                name_[readLen_] = 0;
                pattern_ = readPattern_;
                found_ = true;
            }
            return;
        }
        if (graphic(b) && readLen_ < kNameChars)
        {
            read_[readLen_++] = (char)b;
            return;
        }
        // Not a name after all: the prefix's bytes occurred by chance. The
        // scan goes on, and this byte may open the real prefix.
        reading_ = false;
    }
    // An empty window is zeros, which no prefix begins with, so nothing
    // matches before kPrefixBytes real bytes are in it.
    window_ = window_ << 8 | b;
    for (uint8_t i = 0; i < count_; i++)
    {
        if (window_ == key_[i])
        {
            window_ = 0;
            reading_ = true;
            readPattern_ = i;
            readLen_ = 0;
            return;
        }
    }
}
