#pragma once

#include <stdint.h>

// The snapshot's publish policy: 5 Hz, at once after a request, and once a
// second while only its clocks move (inside the page's 3 s stale limit).
const uint32_t kSnapshotPublishMs = 200;
const uint32_t kSnapshotUnchangedMs = 1000;

class SnapshotPublisher
{
public:
    SnapshotPublisher()
        : gatheredAt_(0), publishedAt_(0), digest_(0), seq_(0) {}

    // Every pass: whether to gather this pass. True records the gather.
    bool due(uint32_t now, bool requestRan)
    {
        if (!requestRan && seq_ != 0 && now - gatheredAt_ < kSnapshotPublishMs)
        {
            return false;
        }
        gatheredAt_ = now;
        return true;
    }

    // After a gather whose JSON fit: whether it goes out. True counts it.
    bool admit(uint32_t now, uint32_t digest, bool requestRan)
    {
        if (!requestRan && digest == digest_ && now - publishedAt_ < kSnapshotUnchangedMs)
        {
            return false;
        }
        digest_ = digest;
        publishedAt_ = now;
        seq_++;
        return true;
    }

    // Publications so far, 0 before the first; the stream sends each once.
    uint32_t seq() const { return seq_; }

private:
    uint32_t gatheredAt_;
    uint32_t publishedAt_;
    uint32_t digest_;
    uint32_t seq_;
};
