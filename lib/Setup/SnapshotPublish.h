#pragma once

#include <stdint.h>

const uint32_t kSnapshotPublishMs = 200;
const uint32_t kSnapshotUnchangedMs = 1000;

class SnapshotPublisher
{
public:
    SnapshotPublisher()
        : gatheredAt_(0), publishedAt_(0), digest_(0), seq_(0) {}

    bool due(uint32_t now, bool requestRan)
    {
        if (!requestRan && seq_ != 0 && now - gatheredAt_ < kSnapshotPublishMs)
        {
            return false;
        }
        gatheredAt_ = now;
        return true;
    }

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

    uint32_t seq() const { return seq_; }

private:
    uint32_t gatheredAt_;
    uint32_t publishedAt_;
    uint32_t digest_;
    uint32_t seq_;
};
