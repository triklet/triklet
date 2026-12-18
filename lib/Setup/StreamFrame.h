#pragma once

#include <stddef.h>
#include <stdint.h>

#include "StreamDrain.h"

constexpr uint32_t kFrameHoldMs = 2000;

constexpr uint32_t kHoldJoinMs = 500;
static_assert(kHoldJoinMs + kFrameHoldMs < kPageStaleMs, "a held document is gathered again before its page polls");

struct DocumentHold
{
    bool held = false;
    uint32_t sinceMs = 0;

    void keep(bool hold, uint32_t now)
    {
        if (hold && !held)
        {
            sinceMs = now;
        }
        held = hold;
    }

    bool joinable(uint32_t now) const { return !held || now - sinceMs < kHoldJoinMs; }
};

class StreamFrame
{
public:
    enum class Part : uint8_t
    {
        Head,
        Body,
        Tail,
        Done
    };

    struct Span
    {
        Part part;
        uint32_t offset;
        uint16_t count;
    };

    void begin(uint16_t head, uint32_t body, uint16_t tail, uint32_t now, uint32_t document = 0)
    {
        head_ = head;
        body_ = body;
        tail_ = tail;
        written_ = 0;
        begunAt_ = now;
        document_ = document;
    }

    Span next(size_t space, size_t window, size_t unackedMax) const
    {
        const size_t allowed = unackedMax - (unacked_ < unackedMax ? unacked_ : unackedMax);
        const size_t room = least(space, least(window, allowed));
        const uint32_t ends[] = {head_, head_ + body_, total()};
        uint32_t start = 0;
        for (uint8_t i = 0; i < 3; i++)
        {
            if (written_ < ends[i])
            {
                const size_t left = ends[i] - written_;
                const bool sliver = (Part)i == Part::Body && space < least(left, window);
                return {(Part)i, written_ - start, (uint16_t)(sliver ? 0 : least(left, room))};
            }
            start = ends[i];
        }
        return {Part::Done, 0, 0};
    }

    void wrote(size_t n)
    {
        written_ += (uint32_t)n;
        unacked_ += (uint32_t)n;
    }

    void acked(size_t n) { unacked_ -= n < unacked_ ? (uint32_t)n : unacked_; }

    bool writing() const { return written_ < total(); }
    size_t unacked() const { return unacked_; }
    uint32_t document() const { return document_; }

    bool stuck(uint32_t now) const { return writing() && now - begunAt_ >= kFrameHoldMs; }

private:
    static size_t least(size_t a, size_t b) { return a < b ? a : b; }
    uint32_t total() const { return head_ + body_ + tail_; }

    uint16_t head_ = 0;
    uint32_t body_ = 0;
    uint16_t tail_ = 0;
    uint32_t written_ = 0;
    uint32_t unacked_ = 0;
    uint32_t begunAt_ = 0;
    uint32_t document_ = 0;
};
