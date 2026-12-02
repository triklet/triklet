#pragma once

#include <stdint.h>

// Says when the UART's auto-baud counters hold a reading of new traffic. The
// C3's counters survive a restart, so the RX FIFO write address (one step per
// stored byte) is the evidence instead. A burst has closed on the first pass
// that finds the address moved since the restart but not since the last pass.
// A wrap back to the start address only delays a reading.
class WireBurst
{
public:
    // The address just after the counters restarted.
    void restarted(uint32_t writeAddress)
    {
        start_ = last_ = writeAddress;
    }

    // Called once a pass with the address as it stands.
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
