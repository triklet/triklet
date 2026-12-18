#pragma once

#include <stddef.h>
#include <stdint.h>

enum class ResponseState : uint8_t
{
    Content,
    WaitAck,
    End,
    Other
};

template <typename Count>
class ResponseShare
{
public:
    void open(Count &count)
    {
        count_ = &count;
        count.open.set(count.open.get() + 1);
    }

    void close()
    {
        if (count_ != nullptr)
        {
            count_->unacked.set(count_->unacked.get() - counted_);
            count_->open.set(count_->open.get() - 1);
        }
    }

    ResponseState settle(ResponseState state, size_t unacked, bool written)
    {
        if (count_ != nullptr)
        {
            count_->unacked.set(count_->unacked.get() + unacked - counted_);
            counted_ = unacked;
        }
        if (written && state == ResponseState::Content)
        {
            state = ResponseState::WaitAck;
        }
        if (state == ResponseState::WaitAck && unacked == 0)
        {
            state = ResponseState::End;
        }
        return state;
    }

private:
    Count *count_ = nullptr;
    size_t counted_ = 0;
};
