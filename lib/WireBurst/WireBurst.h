#pragma once

#include <stdint.h>

class WireBurst
{
public:
    void restarted(uint32_t writeAddress)
    {
        start_ = last_ = writeAddress;
    }

    bool closed(uint32_t writeAddress)
    {
        const bool done = writeAddress == last_ && writeAddress != start_;
        last_ = writeAddress;
        return done;
    }

private:
    uint32_t start_ = 0;
    uint32_t last_ = 0;
};
